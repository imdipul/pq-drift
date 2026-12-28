/*
 * PQ-DRIFT: Duty-Cycle-Amortized Rateless Post-Quantum Key Establishment for Multi-Device LoRaWAN
 * Full ns-3.48 + signetlabdei/lorawan + liboqs (FIPS 203 ML-KEM) + GF(2^8) S-RLNC Simulation Suite
 *
 * Extends Dipul Poudel, IEEE Networking Letters 2026 (DOI: 10.1109/LNET.2026.3745920)
 * for IEEE Internet of Things Journal (IoT-J).
 */

#include "ns3/basic-energy-source-helper.h"
#include "ns3/basic-energy-source.h"
#include "ns3/core-module.h"
#include "ns3/lorawan-module.h"
#include "ns3/mobility-helper.h"
#include "ns3/position-allocator.h"

#include <oqs/oqs.h>
#include <openssl/hmac.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <map>
#include <numeric>
#include <string>
#include <vector>

using namespace ns3;
using namespace lorawan;
using namespace energy;

NS_LOG_COMPONENT_DEFINE("PqDriftIotjSim");

// ============================================================================
// 1. GF(2^8) ARITHMETIC & SYSTEMATIC RLNC (primitive polynomial 0x11D)
// ============================================================================
namespace rlnc
{
static uint8_t gf_exp[512];
static uint8_t gf_log[256];
static bool gf_ready = false;

void
Init()
{
    if (gf_ready)
    {
        return;
    }
    uint16_t x = 1;
    for (int i = 0; i < 255; ++i)
    {
        gf_exp[i] = static_cast<uint8_t>(x);
        gf_log[x] = static_cast<uint8_t>(i);
        x <<= 1;
        if (x & 0x100)
        {
            x ^= 0x11D;
        }
    }
    for (int i = 255; i < 512; ++i)
    {
        gf_exp[i] = gf_exp[i - 255];
    }
    gf_log[0] = 0;
    gf_ready = true;
}

inline uint8_t
Mul(uint8_t a, uint8_t b)
{
    if (a == 0 || b == 0)
    {
        return 0;
    }
    return gf_exp[static_cast<int>(gf_log[a]) + static_cast<int>(gf_log[b])];
}

inline uint8_t
Inv(uint8_t a)
{
    return gf_exp[255 - gf_log[a]];
}

void
GenCodingVec(uint16_t epoch, uint16_t symId, int K, std::vector<uint8_t>& g)
{
    g.assign(K, 0);
    if (symId < K)
    {
        g[symId] = 1;
        return;
    }
    uint32_t state = (static_cast<uint32_t>(epoch) << 16) ^
                     (static_cast<uint32_t>(symId) * 2654435761u) ^ 0x9e3779b9u;
    for (int j = 0; j < K; ++j)
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        uint8_t v = static_cast<uint8_t>(state & 0xFF);
        g[j] = (v == 0) ? 1 : v;
    }
}

void
EncodeSym(const std::vector<uint8_t>& padded, int K, int symLen, const std::vector<uint8_t>& g,
          std::vector<uint8_t>& out)
{
    out.assign(symLen, 0);
    for (int j = 0; j < K; ++j)
    {
        uint8_t coeff = g[j];
        if (coeff == 0)
        {
            continue;
        }
        const uint8_t* row = padded.data() + j * symLen;
        if (coeff == 1)
        {
            for (int b = 0; b < symLen; ++b)
            {
                out[b] ^= row[b];
            }
        }
        else
        {
            int lc = gf_log[coeff];
            for (int b = 0; b < symLen; ++b)
            {
                uint8_t v = row[b];
                if (v)
                {
                    out[b] ^= gf_exp[lc + gf_log[v]];
                }
            }
        }
    }
}

// Incremental rank check + Gaussian elimination over GF(2^8)
bool
TryDecode(const std::vector<std::vector<uint8_t>>& rowsM,
          const std::vector<std::vector<uint8_t>>& rowsY, int K, int symLen,
          std::vector<uint8_t>& decodedOut)
{
    int R = static_cast<int>(rowsM.size());
    if (R < K)
    {
        return false;
    }
    std::vector<uint8_t> M(R * K);
    std::vector<uint8_t> Y(R * symLen);
    for (int r = 0; r < R; ++r)
    {
        std::memcpy(M.data() + r * K, rowsM[r].data(), K);
        std::memcpy(Y.data() + r * symLen, rowsY[r].data(), symLen);
    }

    int pivotRow = 0;
    for (int col = 0; col < K && pivotRow < R; ++col)
    {
        int piv = -1;
        for (int r = pivotRow; r < R; ++r)
        {
            if (M[r * K + col] != 0)
            {
                piv = r;
                break;
            }
        }
        if (piv < 0)
        {
            return false; // rank < K
        }
        if (piv != pivotRow)
        {
            for (int c = 0; c < K; ++c)
            {
                std::swap(M[pivotRow * K + c], M[piv * K + c]);
            }
            for (int b = 0; b < symLen; ++b)
            {
                std::swap(Y[pivotRow * symLen + b], Y[piv * symLen + b]);
            }
        }
        uint8_t inv = Inv(M[pivotRow * K + col]);
        if (inv != 1)
        {
            for (int c = col; c < K; ++c)
            {
                M[pivotRow * K + c] = Mul(M[pivotRow * K + c], inv);
            }
            for (int b = 0; b < symLen; ++b)
            {
                Y[pivotRow * symLen + b] = Mul(Y[pivotRow * symLen + b], inv);
            }
        }
        for (int r = 0; r < R; ++r)
        {
            if (r == pivotRow)
            {
                continue;
            }
            uint8_t factor = M[r * K + col];
            if (factor == 0)
            {
                continue;
            }
            for (int c = col; c < K; ++c)
            {
                M[r * K + c] ^= Mul(factor, M[pivotRow * K + c]);
            }
            int lf = gf_log[factor];
            for (int b = 0; b < symLen; ++b)
            {
                uint8_t v = Y[pivotRow * symLen + b];
                if (v)
                {
                    Y[r * symLen + b] ^= gf_exp[lf + gf_log[v]];
                }
            }
        }
        ++pivotRow;
    }
    if (pivotRow < K)
    {
        return false;
    }
    decodedOut.assign(Y.begin(), Y.begin() + K * symLen);
    return true;
}

uint32_t
ComputeMac4(const uint8_t* key32, uint16_t epoch, uint16_t symId, const uint8_t* sym, int symLen)
{
    uint8_t buf[4 + 256];
    buf[0] = static_cast<uint8_t>(epoch >> 8);
    buf[1] = static_cast<uint8_t>(epoch & 0xFF);
    buf[2] = static_cast<uint8_t>(symId >> 8);
    buf[3] = static_cast<uint8_t>(symId & 0xFF);
    int copyLen = std::min(symLen, 256);
    std::memcpy(buf + 4, sym, copyLen);
    uint8_t out[32];
    unsigned int outLen = 0;
    HMAC(EVP_sha256(), key32, 32, buf, 4 + copyLen, out, &outLen);
    return (static_cast<uint32_t>(out[0]) << 24) | (static_cast<uint32_t>(out[1]) << 16) |
           (static_cast<uint32_t>(out[2]) << 8) | static_cast<uint32_t>(out[3]);
}
} // namespace rlnc

// ============================================================================
// 2. CUSTOM PACKET TAG (carries metadata cleanly across LoraChannel -> GW)
// ============================================================================
class PqDriftTag : public Tag
{
  public:
    uint32_t nodeId{0};
    uint16_t epoch{1};
    uint16_t symId{0};
    uint32_t mac4{0};
    uint8_t kind{0}; // 0=bg, 1=probe_drift, 2=probe_schc, 3=probe_base, 4=spoof

    static TypeId GetTypeId()
    {
        static TypeId tid =
            TypeId("ns3::PqDriftTag").SetParent<Tag>().AddConstructor<PqDriftTag>();
        return tid;
    }

    TypeId GetInstanceTypeId() const override
    {
        return GetTypeId();
    }

    uint32_t GetSerializedSize() const override
    {
        return 4 + 2 + 2 + 4 + 1;
    }

    void Serialize(TagBuffer i) const override
    {
        i.WriteU32(nodeId);
        i.WriteU16(epoch);
        i.WriteU16(symId);
        i.WriteU32(mac4);
        i.WriteU8(kind);
    }

    void Deserialize(TagBuffer i) override
    {
        nodeId = i.ReadU32();
        epoch = i.ReadU16();
        symId = i.ReadU16();
        mac4 = i.ReadU32();
        kind = i.ReadU8();
    }

    void Print(std::ostream& os) const override
    {
        os << "node=" << nodeId << " sym=" << symId << " kind=" << unsigned(kind);
    }
};

// ============================================================================
// 3. HELPER FUNCTIONS (LoRaWAN EU868 parameters)
// ============================================================================
static uint32_t
MaxAppPayloadForSf(uint32_t sf)
{
    if (sf <= 8)
    {
        return 222;
    }
    if (sf == 9)
    {
        return 115;
    }
    return 51;
}

static uint8_t
DrForSf(uint32_t sf)
{
    return static_cast<uint8_t>(12 - sf); // DR0=SF12 .. DR5=SF7
}

static uint32_t
SfForDr(uint8_t dr)
{
    return static_cast<uint32_t>(12 - dr);
}

static double
AirtimeSec(uint32_t phyPayloadBytes, uint32_t sf)
{
    LoraTxParameters params;
    params.spreadingFactor = static_cast<uint8_t>(sf);
    params.bandwidthHz = 125000;
    params.codingRate = CodingRate::CR_4_5;
    params.lowDataRateOptimize = (sf >= 11);
    params.preambleLenSymb = 8;
    params.implicitHeader = false;
    params.crcEnabled = true;
    return LoraPhy::GetTimeOnAir(phyPayloadBytes, params).GetSeconds();
}

// ============================================================================
// 4. PROBE NODE STATE (real liboqs ML-KEM + GF(2^8) S-RLNC)
// ============================================================================
struct ProbeState
{
    uint32_t nodeId{0};
    uint32_t sf{7};
    uint32_t appPayload{222};
    int symLen{215};
    int K{4};
    uint16_t epoch{1};
    uint16_t nextSymId{0};
    uint32_t txCount{0};
    uint32_t rxCount{0};
    uint32_t spoofDropped{0};
    uint32_t spoofCorrupted{0};
    bool started{false};
    bool completed{false};
    bool kemVerified{false};
    Time startTime{Seconds(0)};
    Time finishTime{Seconds(0)};
    double wastedAirtimeSec{0.0};

    // Real liboqs ML-KEM artifacts
    std::vector<uint8_t> ct;
    std::vector<uint8_t> ssEnc;
    std::vector<uint8_t> padded;
    std::vector<uint8_t> epochKey;

    // Server-side decoding buffer
    std::vector<std::vector<uint8_t>> rowsM;
    std::vector<std::vector<uint8_t>> rowsY;
    std::map<uint16_t, std::vector<uint8_t>> sentSymbols; // keyed by symId for real byte delivery

    // SCHC ARQ state
    int schcFragIdx{0};
    int schcTotalFrags{0};
    bool waitingAck{false};

    Ptr<EndDeviceLorawanMac> mac;
    Ptr<LoraNetDevice> dev;
};

// ============================================================================
// 5. EXPERIMENT 1: MULTI-DEVICE ALOHA + CAPTURE + PER (Fig. 2 & Fig. 3)
// ============================================================================
struct AlohaContext
{
    std::string protocol; // pq_drift_mode_d, pq_drift_mode_a, schc_arq, baseline_blocking
    std::string scheme;   // ML-KEM-512, ML-KEM-1024
    uint32_t sf{7};
    double per{0.0};
    double telemPeriodSec{600.0};
    OQS_KEM* kem{nullptr};
    std::vector<uint8_t> nsPk;
    std::vector<uint8_t> nsSk;
    Ptr<UniformRandomVariable> rng;
    Ptr<ExponentialRandomVariable> expRng;
    Ptr<GatewayLorawanMac> gwMac;
    std::map<uint32_t, ProbeState> probes;
    std::vector<Ptr<EndDeviceLorawanMac>> bgMacs;
    uint32_t bgPayloadBytes{222};
    uint32_t completedCount{0};
    uint32_t totalProbes{0};
    bool bgArqRetx{false};
};

static AlohaContext* g_ctx = nullptr;

static void ScheduleProbeSend(uint32_t nodeId);
static void ScheduleBgSend(uint32_t bgIdx);

static void
OnProbeStartSending(uint32_t nodeId, Ptr<const Packet> /*pkt*/, uint32_t /*devId*/)
{
    auto it = g_ctx->probes.find(nodeId);
    if (it == g_ctx->probes.end() || it->second.completed)
    {
        return;
    }
    ProbeState& ps = it->second;
    ps.txCount++;

    if (g_ctx->protocol == "pq_drift_mode_d")
    {
        // Greedy rateless streaming: schedule next symbol 1 ms after TX start (MAC enforces 1% DC)
        Simulator::Schedule(MilliSeconds(1), &ScheduleProbeSend, nodeId);
    }
    else if (g_ctx->protocol == "pq_drift_mode_a")
    {
        // Piggybacked onto periodic telemetry (1 pkt / telemPeriodSec)
        Simulator::Schedule(Seconds(g_ctx->telemPeriodSec), &ScheduleProbeSend, nodeId);
    }
    else if (g_ctx->protocol == "baseline_blocking")
    {
        if (ps.schcFragIdx >= ps.schcTotalFrags)
        {
            ps.completed = true;
            ps.finishTime = Simulator::Now();
            g_ctx->completedCount++;
            if (g_ctx->completedCount == g_ctx->totalProbes)
            {
                Simulator::Stop(Seconds(0));
            }
            return;
        }
        Simulator::Schedule(MilliSeconds(1), &ScheduleProbeSend, nodeId);
    }
    else if (g_ctx->protocol == "schc_arq")
    {
        // Wait for RX1 ACK (1 s + ACK airtime + 50 ms guard); if not ACKed, retransmit
        double waitSec = 1.0 + AirtimeSec(17, ps.sf) + 0.05;
        ps.waitingAck = true;
        uint32_t curTx = ps.txCount;
        Simulator::Schedule(Seconds(waitSec), [nodeId, curTx]() {
            auto it2 = g_ctx->probes.find(nodeId);
            if (it2 == g_ctx->probes.end() || it2->second.completed)
            {
                return;
            }
            // Whether ACK arrived (advanced schcFragIdx) or timed out (retransmit same frag), send next
            if (it2->second.txCount == curTx)
            {
                it2->second.waitingAck = false;
                ScheduleProbeSend(nodeId);
            }
        });
    }
}

static void
ScheduleProbeSend(uint32_t nodeId)
{
    auto it = g_ctx->probes.find(nodeId);
    if (it == g_ctx->probes.end() || it->second.completed)
    {
        return;
    }
    ProbeState& ps = it->second;
    if (!ps.started)
    {
        ps.started = true;
        ps.startTime = Simulator::Now();
    }

    Ptr<Packet> pkt = Create<Packet>(ps.appPayload);
    PqDriftTag tag;
    tag.nodeId = nodeId;
    tag.epoch = ps.epoch;

    if (g_ctx->protocol == "pq_drift_mode_d" || g_ctx->protocol == "pq_drift_mode_a")
    {
        uint16_t sid = ps.nextSymId++;
        std::vector<uint8_t> g, sym;
        rlnc::GenCodingVec(ps.epoch, sid, ps.K, g);
        rlnc::EncodeSym(ps.padded, ps.K, ps.symLen, g, sym);
        uint32_t mac4 = rlnc::ComputeMac4(ps.epochKey.data(), ps.epoch, sid, sym.data(), ps.symLen);
        ps.sentSymbols[sid] = std::move(sym);
        tag.symId = sid;
        tag.mac4 = mac4;
        tag.kind = 1;
    }
    else if (g_ctx->protocol == "schc_arq")
    {
        tag.symId = static_cast<uint16_t>(ps.schcFragIdx);
        tag.kind = 2;
    }
    else // baseline_blocking
    {
        tag.symId = static_cast<uint16_t>(ps.schcFragIdx++);
        tag.kind = 3;
    }

    pkt->AddPacketTag(tag);
    ps.mac->Send(pkt);
}

static void
ScheduleBgSend(uint32_t bgIdx)
{
    if (g_ctx->completedCount >= g_ctx->totalProbes)
    {
        return;
    }
    Ptr<Packet> pkt = Create<Packet>(g_ctx->bgPayloadBytes);
    PqDriftTag tag;
    tag.nodeId = 100000 + bgIdx;
    tag.kind = 0;
    pkt->AddPacketTag(tag);
    g_ctx->bgMacs[bgIdx]->Send(pkt);

    double dt = g_ctx->expRng->GetValue();
    if (dt < 5.0)
    {
        dt = 5.0;
    }
    Simulator::Schedule(Seconds(dt), &ScheduleBgSend, bgIdx);
}

static void
OnGwReceivedPacket(Ptr<const Packet> pkt, uint32_t /*gwDevId*/)
{
    PqDriftTag tag;
    if (!pkt->PeekPacketTag(tag))
    {
        return;
    }
    if (tag.kind == 0)
    {
        // Background traffic: if ARQ mode, lost packets cause retransmissions (handled via lost trace)
        return;
    }
    // Apply controllable channel PER (independent of PHY collision/capture)
    if (g_ctx->per > 0.0 && g_ctx->rng->GetValue(0.0, 1.0) < g_ctx->per)
    {
        return;
    }

    auto it = g_ctx->probes.find(tag.nodeId);
    if (it == g_ctx->probes.end() || it->second.completed)
    {
        return;
    }
    ProbeState& ps = it->second;

    if (tag.kind == 1) // PQ-DRIFT Mode D or Mode A
    {
        auto symIt = ps.sentSymbols.find(tag.symId);
        if (symIt == ps.sentSymbols.end())
        {
            return;
        }
        // Real 4-byte HMAC-SHA256 anti-DCE check
        uint32_t expectedMac = rlnc::ComputeMac4(ps.epochKey.data(), tag.epoch, tag.symId,
                                                 symIt->second.data(), ps.symLen);
        if (expectedMac != tag.mac4)
        {
            ps.spoofDropped++;
            return;
        }
        std::vector<uint8_t> g;
        rlnc::GenCodingVec(tag.epoch, tag.symId, ps.K, g);
        ps.rowsM.push_back(std::move(g));
        ps.rowsY.push_back(symIt->second);
        ps.rxCount++;

        if (static_cast<int>(ps.rowsM.size()) >= ps.K)
        {
            std::vector<uint8_t> decoded;
            if (rlnc::TryDecode(ps.rowsM, ps.rowsY, ps.K, ps.symLen, decoded))
            {
                // Real FIPS 203 ML-KEM Decapsulation & bit-exact check!
                std::vector<uint8_t> ssDec(g_ctx->kem->length_shared_secret);
                OQS_KEM_decaps(g_ctx->kem, ssDec.data(), decoded.data(), g_ctx->nsSk.data());
                ps.kemVerified = (std::memcmp(ssDec.data(), ps.ssEnc.data(), ssDec.size()) == 0);
                // Add single 17-byte RX1 completion ACK (1.0 s + airtime)
                double rx1AckSec = 1.0 + AirtimeSec(17, ps.sf);
                ps.completed = true;
                ps.finishTime = Simulator::Now() + Seconds(rx1AckSec);
                g_ctx->completedCount++;
                if (g_ctx->completedCount == g_ctx->totalProbes)
                {
                    Simulator::Stop(Seconds(rx1AckSec + 0.1));
                }
            }
        }
    }
    else if (tag.kind == 2) // SCHC ACK-on-Error
    {
        if (tag.symId != ps.schcFragIdx)
        {
            return;
        }
        // Check downlink ACK delivery (subject to 5% gateway contention + channel PER)
        double pDlOk = 0.95 * (1.0 - g_ctx->per);
        if (g_ctx->rng->GetValue(0.0, 1.0) < pDlOk)
        {
            ps.rxCount++;
            ps.schcFragIdx++;
            if (ps.schcFragIdx >= ps.schcTotalFrags)
            {
                double rx1AckSec = 1.0 + AirtimeSec(17, ps.sf);
                ps.completed = true;
                ps.finishTime = Simulator::Now() + Seconds(rx1AckSec);
                g_ctx->completedCount++;
                if (g_ctx->completedCount == g_ctx->totalProbes)
                {
                    Simulator::Stop(Seconds(rx1AckSec + 0.1));
                }
            }
        }
    }
}

static void
OnGwLostPacketBgArq(Ptr<const Packet> pkt, uint32_t /*gwDevId*/)
{
    if (!g_ctx || !g_ctx->bgArqRetx || g_ctx->completedCount >= g_ctx->totalProbes)
    {
        return;
    }
    PqDriftTag tag;
    if (!pkt->PeekPacketTag(tag) || tag.kind != 0)
    {
        return;
    }
    // Under ARQ, a collided background packet triggers a retransmission (models ALOHA-ARQ cascade!)
    uint32_t bgIdx = tag.nodeId - 100000;
    if (bgIdx < g_ctx->bgMacs.size())
    {
        double backoff = g_ctx->rng->GetValue(2.0, 15.0);
        Simulator::Schedule(Seconds(backoff), [bgIdx]() {
            if (g_ctx->completedCount >= g_ctx->totalProbes)
            {
                return;
            }
            Ptr<Packet> retx = Create<Packet>(g_ctx->bgPayloadBytes);
            PqDriftTag t;
            t.nodeId = 100000 + bgIdx;
            t.kind = 0;
            retx->AddPacketTag(t);
            g_ctx->bgMacs[bgIdx]->Send(retx);
        });
    }
}

static int
RunAlohaExperiment(const std::string& protocol, const std::string& scheme, uint32_t sf,
                   uint32_t nNodes, double per, uint32_t nProbes, uint32_t seed, bool printSamples)
{
    RngSeedManager::SetSeed(2026);
    RngSeedManager::SetRun(seed);

    const char* alg = (scheme == "ML-KEM-512") ? OQS_KEM_alg_ml_kem_512 : OQS_KEM_alg_ml_kem_1024;
    OQS_KEM* kem = OQS_KEM_new(alg);
    NS_ASSERT(kem != nullptr);

    AlohaContext ctx;
    ctx.protocol = protocol;
    ctx.scheme = scheme;
    ctx.sf = sf;
    ctx.per = per;
    ctx.kem = kem;
    ctx.nsPk.resize(kem->length_public_key);
    ctx.nsSk.resize(kem->length_secret_key);
    OQS_KEM_keypair(kem, ctx.nsPk.data(), ctx.nsSk.data());
    ctx.rng = CreateObject<UniformRandomVariable>();
    ctx.expRng = CreateObject<ExponentialRandomVariable>();
    ctx.expRng->SetAttribute("Mean", DoubleValue(600.0));
    ctx.bgPayloadBytes = MaxAppPayloadForSf(sf);
    ctx.bgArqRetx = (protocol == "schc_arq");
    ctx.totalProbes = std::min(nProbes, nNodes);
    g_ctx = &ctx;

    // Channel
    Ptr<LogDistancePropagationLossModel> loss = CreateObject<LogDistancePropagationLossModel>();
    loss->SetPathLossExponent(3.76);
    loss->SetReference(1, 7.7);
    Ptr<PropagationDelayModel> delay = CreateObject<ConstantSpeedPropagationDelayModel>();
    Ptr<LoraChannel> channel = CreateObject<LoraChannel>(loss, delay);

    // Positions: Uniform disc within sensitivity range so collisions+capture are isolated cleanly
    double discRadius = (sf == 7) ? 1400.0 : 3500.0;
    MobilityHelper edMob;
    edMob.SetPositionAllocator("ns3::UniformDiscPositionAllocator",
                               "rho",
                               DoubleValue(discRadius),
                               "X",
                               DoubleValue(0.0),
                               "Y",
                               DoubleValue(0.0));
    edMob.SetMobilityModel("ns3::ConstantPositionMobilityModel");

    NodeContainer endDevices;
    endDevices.Create(nNodes);
    edMob.Install(endDevices);

    NodeContainer gateways;
    gateways.Create(1);
    MobilityHelper gwMob;
    Ptr<ListPositionAllocator> gwPos = CreateObject<ListPositionAllocator>();
    gwPos->Add(Vector(0, 0, 15.0));
    gwMob.SetPositionAllocator(gwPos);
    gwMob.SetMobilityModel("ns3::ConstantPositionMobilityModel");
    gwMob.Install(gateways);

    LoraPhyHelper phyHelper;
    phyHelper.SetChannel(channel);
    LorawanMacHelper macHelper;
    macHelper.SetRegion(LorawanMacHelper::EU);
    LoraHelper helper;

    phyHelper.SetDeviceType(LoraPhyHelper::ED);
    macHelper.SetDeviceType(LorawanMacHelper::ED_A);
    helper.Install(phyHelper, macHelper, endDevices);

    phyHelper.SetDeviceType(LoraPhyHelper::GW);
    macHelper.SetDeviceType(LorawanMacHelper::GW);
    helper.Install(phyHelper, macHelper, gateways);

    Ptr<LoraNetDevice> gwDev = DynamicCast<LoraNetDevice>(gateways.Get(0)->GetDevice(0));
    ctx.gwMac = DynamicCast<GatewayLorawanMac>(gwDev->GetMac());
    gwDev->GetPhy()->TraceConnectWithoutContext("ReceivedPacket",
                                                MakeCallback(&OnGwReceivedPacket));
    if (ctx.bgArqRetx)
    {
        gwDev->GetPhy()->TraceConnectWithoutContext("LostPacketBecauseInterference",
                                                    MakeCallback(&OnGwLostPacketBgArq));
    }

    uint8_t dr = DrForSf(sf);
    uint32_t M = MaxAppPayloadForSf(sf);
    uint32_t totalBidirBytes = static_cast<uint32_t>(kem->length_public_key + kem->length_ciphertext);

    // Setup probe nodes [0 .. totalProbes-1]
    for (uint32_t i = 0; i < ctx.totalProbes; ++i)
    {
        Ptr<LoraNetDevice> dev = DynamicCast<LoraNetDevice>(endDevices.Get(i)->GetDevice(0));
        Ptr<EndDeviceLorawanMac> mac = DynamicCast<EndDeviceLorawanMac>(dev->GetMac());
        mac->SetDataRate(dr);

        ProbeState ps;
        ps.nodeId = i;
        ps.sf = sf;
        ps.appPayload = M;
        ps.mac = mac;
        ps.dev = dev;
        ps.epoch = 1;
        ps.epochKey.assign(32, static_cast<uint8_t>(0xA0 + (i & 0x1F)));

        // Real FIPS 203 ML-KEM encapsulation
        ps.ct.resize(kem->length_ciphertext);
        ps.ssEnc.resize(kem->length_shared_secret);
        OQS_KEM_encaps(kem, ps.ct.data(), ps.ssEnc.data(), ctx.nsPk.data());

        if (protocol == "pq_drift_mode_a")
        {
            ps.symLen = static_cast<int>(M) - 16 - 7; // 16 B telemetry + 7 B DRIFT header
        }
        else
        {
            ps.symLen = static_cast<int>(M) - 7; // 7 B DRIFT header
        }
        ps.K = static_cast<int>((ps.ct.size() + ps.symLen - 1) / ps.symLen);
        ps.padded.assign(ps.K * ps.symLen, 0);
        std::memcpy(ps.padded.data(), ps.ct.data(), ps.ct.size());
        ps.schcTotalFrags = static_cast<int>((totalBidirBytes + M - 1) / M);

        ctx.probes[i] = std::move(ps);
        dev->GetPhy()->TraceConnectWithoutContext(
            "StartSending", MakeBoundCallback(&OnProbeStartSending, i));

        double startOffset = 200.0 + ctx.rng->GetValue(0.0, 200.0);
        Simulator::Schedule(Seconds(startOffset), &ScheduleProbeSend, i);
    }

    // Setup background nodes [totalProbes .. nNodes-1]
    for (uint32_t i = ctx.totalProbes; i < nNodes; ++i)
    {
        Ptr<LoraNetDevice> dev = DynamicCast<LoraNetDevice>(endDevices.Get(i)->GetDevice(0));
        Ptr<EndDeviceLorawanMac> mac = DynamicCast<EndDeviceLorawanMac>(dev->GetMac());
        mac->SetDataRate(dr);
        uint32_t bgIdx = static_cast<uint32_t>(ctx.bgMacs.size());
        ctx.bgMacs.push_back(mac);
        double firstTx = ctx.rng->GetValue(1.0, 600.0);
        Simulator::Schedule(Seconds(firstTx), &ScheduleBgSend, bgIdx);
    }

    double simCeilingHours = (sf == 7) ? 6.0 : 48.0;
    if (protocol == "pq_drift_mode_a")
    {
        simCeilingHours = (sf == 7) ? 8.0 : 30.0;
    }
    Simulator::Stop(Hours(simCeilingHours));
    Simulator::Run();
    Simulator::Destroy();

    // Collect results
    std::vector<double> times;
    uint32_t verified = 0;
    double sumTx = 0.0;
    for (const auto& kv : ctx.probes)
    {
        const ProbeState& ps = kv.second;
        if (ps.completed)
        {
            double dt = (ps.finishTime - ps.startTime).GetSeconds();
            times.push_back(dt);
            sumTx += ps.txCount;
            if (ps.kemVerified)
            {
                verified++;
            }
            if (printSamples)
            {
                std::cout << "SAMPLE," << protocol << "," << scheme << "," << sf << "," << nNodes
                          << "," << per << "," << seed << "," << ps.nodeId << "," << std::fixed
                          << std::setprecision(3) << dt << "," << ps.txCount << ","
                          << (ps.kemVerified ? 1 : 0) << "\n";
            }
        }
    }

    double mean = 0.0, stdDev = 0.0, ci95 = 0.0;
    if (!times.empty())
    {
        mean = std::accumulate(times.begin(), times.end(), 0.0) / times.size();
        double var = 0.0;
        for (double v : times)
        {
            var += (v - mean) * (v - mean);
        }
        if (times.size() > 1)
        {
            stdDev = std::sqrt(var / (times.size() - 1));
            ci95 = 1.96 * stdDev / std::sqrt(static_cast<double>(times.size()));
        }
    }
    double avgTx = times.empty() ? 0.0 : (sumTx / times.size());

    std::cout << "ALOHA_SUMMARY," << protocol << "," << scheme << "," << sf << "," << nNodes << ","
              << per << "," << seed << "," << times.size() << "," << ctx.totalProbes << ","
              << verified << "," << std::fixed << std::setprecision(3) << mean << "," << stdDev
              << "," << ci95 << "," << avgTx << "\n";

    OQS_KEM_free(kem);
    g_ctx = nullptr;
    return 0;
}

// ============================================================================
// 6. EXPERIMENT 2: DATASHEET ENERGY MODEL (SX1262 & SX1276 via ns-3 Energy)
// ============================================================================
struct EnergyStateTracker
{
    EndDeviceLoraPhy::State lastState{EndDeviceLoraPhy::State::SLEEP};
    Time lastTime{Seconds(0)};
    double txSec{0.0};
    double rxSec{0.0};
    double sleepSec{0.0};
    double standbySec{0.0};

    void Update(EndDeviceLoraPhy::State newState)
    {
        Time now = Simulator::Now();
        double dt = (now - lastTime).GetSeconds();
        if (dt > 0)
        {
            switch (lastState)
            {
            case EndDeviceLoraPhy::State::TX:
                txSec += dt;
                break;
            case EndDeviceLoraPhy::State::RX_ENABLED:
            case EndDeviceLoraPhy::State::RX_ACTIVE:
                rxSec += dt;
                break;
            case EndDeviceLoraPhy::State::STANDBY:
                standbySec += dt;
                break;
            default:
                sleepSec += dt;
                break;
            }
        }
        lastState = newState;
        lastTime = now;
    }
};

static EnergyStateTracker* g_eTrack = nullptr;
static void
OnPhyStateChange(EndDeviceLoraPhy::State /*oldS*/, EndDeviceLoraPhy::State newS)
{
    if (g_eTrack)
    {
        g_eTrack->Update(newS);
    }
}

static int
RunEnergyExperiment(const std::string& radio, const std::string& scheme, uint32_t sf,
                    const std::string& mode, double per, uint32_t seed)
{
    RngSeedManager::SetSeed(3026);
    RngSeedManager::SetRun(seed);

    double vdd = 3.3;
    double iTx = (radio == "SX1262") ? 45.0e-3 : 44.0e-3;
    double iRx = (radio == "SX1262") ? 4.6e-3 : 11.5e-3;
    double iSleep = (radio == "SX1262") ? 0.6e-6 : 1.5e-6;
    double eMcuMj = (scheme == "ML-KEM-512") ? 0.27 : 0.80; // Cortex-M4 pqm4

    const char* alg = (scheme == "ML-KEM-512") ? OQS_KEM_alg_ml_kem_512 : OQS_KEM_alg_ml_kem_1024;
    OQS_KEM* kem = OQS_KEM_new(alg);
    uint32_t M = MaxAppPayloadForSf(sf);
    uint32_t ctBytes = static_cast<uint32_t>(kem->length_ciphertext);
    uint32_t bidirBytes = static_cast<uint32_t>(kem->length_public_key + kem->length_ciphertext);

    uint32_t payloadBytes = M;
    int neededSuccess = 0;
    double txIntervalSec = 0.0; // 0 = greedy duty cycle
    double mcuMultiplier = 1.0;

    if (mode == "baseline")
    {
        neededSuccess = static_cast<int>((bidirBytes + M - 1) / M);
        mcuMultiplier = 2.0; // KeyGen + Encaps
    }
    else if (mode == "mode_d")
    {
        int sD = static_cast<int>(M) - 7;
        neededSuccess = static_cast<int>((ctBytes + sD - 1) / sD);
    }
    else if (mode == "mode_a_piggy")
    {
        int sA = static_cast<int>(M) - 16 - 7;
        neededSuccess = static_cast<int>((ctBytes + sA - 1) / sA);
        txIntervalSec = 600.0;
    }
    else if (mode == "mode_a_telem_only")
    {
        int sA = static_cast<int>(M) - 16 - 7;
        neededSuccess = static_cast<int>((ctBytes + sA - 1) / sA);
        payloadBytes = 16;
        txIntervalSec = 600.0;
        mcuMultiplier = 0.0;
    }
    OQS_KEM_free(kem);

    Ptr<LogDistancePropagationLossModel> loss = CreateObject<LogDistancePropagationLossModel>();
    loss->SetPathLossExponent(3.76);
    loss->SetReference(1, 7.7);
    Ptr<LoraChannel> channel =
        CreateObject<LoraChannel>(loss, CreateObject<ConstantSpeedPropagationDelayModel>());

    MobilityHelper mob;
    Ptr<ListPositionAllocator> pos = CreateObject<ListPositionAllocator>();
    pos->Add(Vector(500, 0, 0));
    pos->Add(Vector(0, 0, 15));
    mob.SetPositionAllocator(pos);
    mob.SetMobilityModel("ns3::ConstantPositionMobilityModel");

    NodeContainer ed, gw;
    ed.Create(1);
    gw.Create(1);
    mob.Install(ed);
    mob.Install(gw);

    LoraPhyHelper phyH;
    phyH.SetChannel(channel);
    LorawanMacHelper macH;
    macH.SetRegion(LorawanMacHelper::EU);
    LoraHelper helper;

    phyH.SetDeviceType(LoraPhyHelper::ED);
    macH.SetDeviceType(LorawanMacHelper::ED_A);
    NetDeviceContainer edDevs = helper.Install(phyH, macH, ed);

    phyH.SetDeviceType(LoraPhyHelper::GW);
    macH.SetDeviceType(LorawanMacHelper::GW);
    helper.Install(phyH, macH, gw);

    Ptr<LoraNetDevice> edDev = DynamicCast<LoraNetDevice>(edDevs.Get(0));
    Ptr<EndDeviceLorawanMac> edMac = DynamicCast<EndDeviceLorawanMac>(edDev->GetMac());
    edMac->SetDataRate(DrForSf(sf));

    // Install real ns-3 LoraRadioEnergyModel with exact datasheet currents
    BasicEnergySourceHelper srcH;
    srcH.Set("BasicEnergySourceInitialEnergyJ", DoubleValue(10000.0));
    srcH.Set("BasicEnergySupplyVoltageV", DoubleValue(vdd));
    EnergySourceContainer sources = srcH.Install(ed);

    LoraRadioEnergyModelHelper radioH;
    radioH.Set("SleepCurrentA", DoubleValue(iSleep));
    radioH.Set("StandbyCurrentA", DoubleValue(iSleep));
    radioH.Set("RxCurrentA", DoubleValue(iRx));
    radioH.Set("TxCurrentA", DoubleValue(iTx));
    DeviceEnergyModelContainer models = radioH.Install(edDevs, sources);

    EnergyStateTracker tracker;
    g_eTrack = &tracker;
    Ptr<EndDeviceLoraPhy> edPhy = DynamicCast<EndDeviceLoraPhy>(edDev->GetPhy());
    edPhy->TraceConnectWithoutContext("EndDeviceState", MakeCallback(&OnPhyStateChange));

    Ptr<UniformRandomVariable> rng = CreateObject<UniformRandomVariable>();
    int rxOk = 0;
    int txSent = 0;
    bool done = false;

    std::function<void()> sendOne;
    sendOne = [&]() {
        if (done)
        {
            return;
        }
        Ptr<Packet> p = Create<Packet>(payloadBytes);
        edMac->Send(p);
    };

    // Hook StartSending to drive exact number of packets under PER
    auto onTx = [&](Ptr<const Packet> /*p*/, uint32_t /*id*/) {
        txSent++;
        if (rng->GetValue(0.0, 1.0) >= per)
        {
            rxOk++;
        }
        if (rxOk >= neededSuccess)
        {
            done = true;
            // Allow final RX1/RX2 window to finish cleanly (~2.5 s)
            Simulator::Stop(Seconds(2.5));
            return;
        }
        if (txIntervalSec > 0.0)
        {
            Simulator::Schedule(Seconds(txIntervalSec), [&]() { sendOne(); });
        }
        else
        {
            Simulator::Schedule(MilliSeconds(1), [&]() { sendOne(); });
        }
    };

    // Use static trampoline for ns-3 MakeCallback
    static std::function<void(Ptr<const Packet>, uint32_t)> s_onTx;
    s_onTx = onTx;
    struct Trampoline
    {
        static void Call(Ptr<const Packet> p, uint32_t id)
        {
            s_onTx(p, id);
        }
    };
    edDev->GetPhy()->TraceConnectWithoutContext("StartSending", MakeCallback(&Trampoline::Call));

    Simulator::Schedule(Seconds(1.0), [&]() { sendOne(); });
    Simulator::Stop(Hours(40));
    Simulator::Run();
    tracker.Update(EndDeviceLoraPhy::State::SLEEP);

    Ptr<BasicEnergySource> basicSrc = DynamicCast<BasicEnergySource>(sources.Get(0));
    double ns3TotalMj = (10000.0 - basicSrc->GetRemainingEnergy()) * 1e3;
    double txMj = vdd * iTx * tracker.txSec * 1e3;
    double rxMj = vdd * iRx * tracker.rxSec * 1e3;
    double sleepMj = vdd * iSleep * (tracker.sleepSec + tracker.standbySec) * 1e3;
    double mcuMj = mcuMultiplier * eMcuMj;
    double totalMj = txMj + rxMj + sleepMj + mcuMj;

    std::cout << "ENERGY," << radio << "," << scheme << "," << sf << "," << mode << "," << per
              << "," << seed << "," << txSent << "," << std::fixed << std::setprecision(3) << txMj
              << "," << rxMj << "," << sleepMj << "," << mcuMj << "," << totalMj << ","
              << ns3TotalMj << "," << tracker.txSec << "," << tracker.rxSec << "\n";

    Simulator::Destroy();
    g_eTrack = nullptr;
    return 0;
}

// ============================================================================
// 7. EXPERIMENT 3: GATEWAY DOWNLINK CAPACITY (EU868 g1 1% & g3 RX2 10%)
// ============================================================================
static int
RunGatewayDlExperiment()
{
    // Directly exercise ns-3 GatewayLorawanMac duty-cycle enforcement over a 1-hour epoch
    Ptr<LogDistancePropagationLossModel> loss = CreateObject<LogDistancePropagationLossModel>();
    Ptr<LoraChannel> channel =
        CreateObject<LoraChannel>(loss, CreateObject<ConstantSpeedPropagationDelayModel>());

    const std::vector<std::pair<std::string, uint32_t>> bands = {
        {"EU868_g1_1pct", 868100000},
        {"EU868_g3_10pct", 869525000},
    };
    const std::vector<std::string> schemes = {"ML-KEM-512", "ML-KEM-1024"};
    const std::vector<uint32_t> sfs = {7, 12};

    std::cout << "band,scheme,sf,protocol,dl_bytes_per_node,dl_pkts_per_node,dl_airtime_s,n_max_per_hour\n";

    for (const auto& band : bands)
    {
        for (const auto& scheme : schemes)
        {
            uint32_t ctBytes = (scheme == "ML-KEM-512") ? 768 : 1568;
            for (uint32_t sf : sfs)
            {
                uint32_t M = MaxAppPayloadForSf(sf);
                uint32_t nBidir = (ctBytes + M - 1) / M;

                for (const std::string proto : {"bidirectional", "pq_drift"})
                {
                    NodeContainer gw;
                    gw.Create(1);
                    MobilityHelper mob;
                    mob.SetMobilityModel("ns3::ConstantPositionMobilityModel");
                    mob.Install(gw);

                    LoraPhyHelper phyH;
                    phyH.SetChannel(channel);
                    phyH.SetDeviceType(LoraPhyHelper::GW);
                    LorawanMacHelper macH;
                    macH.SetRegion(LorawanMacHelper::EU);
                    macH.SetDeviceType(LorawanMacHelper::GW);
                    LoraHelper helper;
                    NetDeviceContainer gwDevs = helper.Install(phyH, macH, gw);

                    Ptr<LoraNetDevice> gwDev = DynamicCast<LoraNetDevice>(gwDevs.Get(0));
                    Ptr<GatewayLorawanMac> gwMac =
                        DynamicCast<GatewayLorawanMac>(gwDev->GetMac());

                    uint32_t pktSize = (proto == "pq_drift") ? 17 : (M + 13);
                    uint32_t pktsPerNode = (proto == "pq_drift") ? 1 : nBidir;
                    uint32_t pktsSent = 0;
                    double singleAir = AirtimeSec(pktSize, sf);

                    // Drive gateway downlink packets through real GatewayLorawanMac::Send() over 3600 s
                    std::function<void()> trySend;
                    trySend = [&]() {
                        if (Simulator::Now() >= Seconds(3600.0))
                        {
                            return;
                        }
                        Time wait = gwMac->GetWaitTime(band.second);
                        if (wait.IsStrictlyPositive())
                        {
                            if (Simulator::Now() + wait < Seconds(3600.0))
                            {
                                Simulator::Schedule(wait + MicroSeconds(10), [&]() { trySend(); });
                            }
                            return;
                        }
                        Ptr<Packet> p = Create<Packet>(pktSize);
                        LoraTag tag;
                        tag.SetDataRate(DrForSf(sf));
                        tag.SetFrequency(band.second);
                        p->AddPacketTag(tag);
                        gwMac->Send(p);
                        pktsSent++;
                        Simulator::Schedule(Seconds(singleAir) + MicroSeconds(100),
                                            [&]() { trySend(); });
                    };

                    Simulator::Schedule(Seconds(0.001), [&]() { trySend(); });
                    Simulator::Stop(Seconds(3600.0));
                    Simulator::Run();
                    Simulator::Destroy();

                    uint32_t nMax = pktsSent / pktsPerNode;
                    std::cout << band.first << "," << scheme << "," << sf << "," << proto << ","
                              << (pktSize * pktsPerNode) << "," << pktsPerNode << "," << std::fixed
                              << std::setprecision(4) << (singleAir * pktsPerNode) << "," << nMax
                              << "\n";
                }
            }
        }
    }
    return 0;
}

// ============================================================================
// 8. EXPERIMENT 4: MULTI-SF ADR-ENABLED CELL (N = 1000, 5 km disc, Fig. 6a)
// ============================================================================
static int
RunAdrExperiment(const std::string& scheme, uint32_t nNodes, double per, uint32_t seed)
{
    RngSeedManager::SetSeed(4026);
    RngSeedManager::SetRun(seed);

    Ptr<LogDistancePropagationLossModel> loss = CreateObject<LogDistancePropagationLossModel>();
    loss->SetPathLossExponent(3.76);
    loss->SetReference(1, 7.7);
    Ptr<LoraChannel> channel =
        CreateObject<LoraChannel>(loss, CreateObject<ConstantSpeedPropagationDelayModel>());

    MobilityHelper edMob;
    edMob.SetPositionAllocator("ns3::UniformDiscPositionAllocator",
                               "rho",
                               DoubleValue(7500.0),
                               "X",
                               DoubleValue(0.0),
                               "Y",
                               DoubleValue(0.0));
    edMob.SetMobilityModel("ns3::ConstantPositionMobilityModel");

    NodeContainer endDevices, gateways;
    endDevices.Create(nNodes);
    gateways.Create(1);
    edMob.Install(endDevices);

    MobilityHelper gwMob;
    Ptr<ListPositionAllocator> gwPos = CreateObject<ListPositionAllocator>();
    gwPos->Add(Vector(0, 0, 15.0));
    gwMob.SetPositionAllocator(gwPos);
    gwMob.SetMobilityModel("ns3::ConstantPositionMobilityModel");
    gwMob.Install(gateways);

    LoraPhyHelper phyH;
    phyH.SetChannel(channel);
    LorawanMacHelper macH;
    macH.SetRegion(LorawanMacHelper::EU);
    LoraHelper helper;

    phyH.SetDeviceType(LoraPhyHelper::ED);
    macH.SetDeviceType(LorawanMacHelper::ED_A);
    helper.Install(phyH, macH, endDevices);

    phyH.SetDeviceType(LoraPhyHelper::GW);
    macH.SetDeviceType(LorawanMacHelper::GW);
    helper.Install(phyH, macH, gateways);

    // Real signetlabdei/lorawan ADR initial SF assignment across the 5 km disc
    std::vector<int> sfDist = LorawanMacHelper::SetSpreadingFactorsUp(endDevices, gateways, channel);

    const char* alg = (scheme == "ML-KEM-512") ? OQS_KEM_alg_ml_kem_512 : OQS_KEM_alg_ml_kem_1024;
    OQS_KEM* kem = OQS_KEM_new(alg);

    AlohaContext ctx;
    ctx.protocol = "pq_drift_mode_d";
    ctx.scheme = scheme;
    ctx.per = per;
    ctx.kem = kem;
    ctx.nsPk.resize(kem->length_public_key);
    ctx.nsSk.resize(kem->length_secret_key);
    OQS_KEM_keypair(kem, ctx.nsPk.data(), ctx.nsSk.data());
    ctx.rng = CreateObject<UniformRandomVariable>();
    ctx.expRng = CreateObject<ExponentialRandomVariable>();
    ctx.expRng->SetAttribute("Mean", DoubleValue(600.0));
    ctx.bgPayloadBytes = 51;
    g_ctx = &ctx;

    Ptr<LoraNetDevice> gwDev = DynamicCast<LoraNetDevice>(gateways.Get(0)->GetDevice(0));
    gwDev->GetPhy()->TraceConnectWithoutContext("ReceivedPacket",
                                                MakeCallback(&OnGwReceivedPacket));

    // Sample up to 20 probe nodes per SF (across all 6 SFs) so every SF has rich statistics
    std::map<uint32_t, uint32_t> probesPerSf;
    for (uint32_t i = 0; i < nNodes; ++i)
    {
        Ptr<LoraNetDevice> dev = DynamicCast<LoraNetDevice>(endDevices.Get(i)->GetDevice(0));
        Ptr<EndDeviceLorawanMac> mac = DynamicCast<EndDeviceLorawanMac>(dev->GetMac());
        uint32_t sf = SfForDr(mac->GetDataRate());
        if (probesPerSf[sf] < 20)
        {
            probesPerSf[sf]++;
            uint32_t M = MaxAppPayloadForSf(sf);
            ProbeState ps;
            ps.nodeId = i;
            ps.sf = sf;
            ps.appPayload = M;
            ps.mac = mac;
            ps.dev = dev;
            ps.epoch = 1;
            ps.epochKey.assign(32, static_cast<uint8_t>(0xB0 + (i & 0x1F)));
            ps.ct.resize(kem->length_ciphertext);
            ps.ssEnc.resize(kem->length_shared_secret);
            OQS_KEM_encaps(kem, ps.ct.data(), ps.ssEnc.data(), ctx.nsPk.data());
            ps.symLen = static_cast<int>(M) - 7;
            ps.K = static_cast<int>((ps.ct.size() + ps.symLen - 1) / ps.symLen);
            ps.padded.assign(ps.K * ps.symLen, 0);
            std::memcpy(ps.padded.data(), ps.ct.data(), ps.ct.size());
            ctx.probes[i] = std::move(ps);
            ctx.totalProbes++;
            dev->GetPhy()->TraceConnectWithoutContext(
                "StartSending", MakeBoundCallback(&OnProbeStartSending, i));
            Simulator::Schedule(Seconds(100.0 + ctx.rng->GetValue(0.0, 200.0)),
                                &ScheduleProbeSend, i);
        }
        else
        {
            uint32_t bgIdx = static_cast<uint32_t>(ctx.bgMacs.size());
            ctx.bgMacs.push_back(mac);
            Simulator::Schedule(Seconds(ctx.rng->GetValue(1.0, 600.0)), &ScheduleBgSend, bgIdx);
        }
    }

    Simulator::Stop(Hours(24));
    Simulator::Run();
    Simulator::Destroy();

    // Print SF distribution and per-probe samples
    for (size_t idx = 0; idx < sfDist.size(); ++idx)
    {
        std::cout << "ADR_SFDIST," << scheme << "," << nNodes << "," << seed << "," << (7 + idx)
                  << "," << sfDist[idx] << "\n";
    }
    for (const auto& kv : ctx.probes)
    {
        const ProbeState& ps = kv.second;
        if (ps.completed)
        {
            double dt = (ps.finishTime - ps.startTime).GetSeconds();
            std::cout << "ADR_SAMPLE," << scheme << "," << nNodes << "," << seed << "," << ps.sf
                      << "," << std::fixed << std::setprecision(3) << dt << "," << ps.txCount
                      << "," << (ps.kemVerified ? 1 : 0) << "\n";
        }
    }

    OQS_KEM_free(kem);
    g_ctx = nullptr;
    return 0;
}

// ============================================================================
// 9. EXPERIMENT 5: ADVERSARIAL DCE SPOOFING STRESS-TEST (Fig. 6b)
// ============================================================================
static int
RunDceExperiment(const std::string& scheme, uint32_t sf, uint32_t spoofPerHour, uint32_t seed)
{
    RngSeedManager::SetSeed(5026);
    RngSeedManager::SetRun(seed);

    const char* alg = (scheme == "ML-KEM-512") ? OQS_KEM_alg_ml_kem_512 : OQS_KEM_alg_ml_kem_1024;
    OQS_KEM* kem = OQS_KEM_new(alg);
    std::vector<uint8_t> pk(kem->length_public_key), sk(kem->length_secret_key);
    OQS_KEM_keypair(kem, pk.data(), sk.data());

    uint32_t M = MaxAppPayloadForSf(sf);
    int sD = static_cast<int>(M) - 7;
    int K_drift = static_cast<int>((kem->length_ciphertext + sD - 1) / sD);
    int K_schc = static_cast<int>((kem->length_public_key + kem->length_ciphertext + M - 1) / M);
    double tPkt = AirtimeSec(M + 13, sf);
    double tSessionDrift = (K_drift - 1) * (tPkt / 0.01) + 1.0;
    double tSessionSchc = (K_schc - 1) * (tPkt / 0.01) + 1.0;

    Ptr<UniformRandomVariable> rng = CreateObject<UniformRandomVariable>();
    const uint32_t nTrials = 200;

    uint32_t driftSuccess = 0, schcSuccess = 0;
    double driftWastedSec = 0.0, schcWastedSec = 0.0;
    uint32_t driftSpoofChecked = 0, driftSpoofRejected = 0;

    std::vector<uint8_t> epochKey(32, 0x77);
    std::vector<uint8_t> fakeSym(sD, 0xDE);

    for (uint32_t tr = 0; tr < nTrials; ++tr)
    {
        // Real ML-KEM session
        std::vector<uint8_t> ct(kem->length_ciphertext), ss(kem->length_shared_secret);
        OQS_KEM_encaps(kem, ct.data(), ss.data(), pk.data());

        // Poisson number of spoofed frames arriving during handshake window
        double lambdaDrift = (static_cast<double>(spoofPerHour) / 3600.0) * tSessionDrift;
        double lambdaSchc = (static_cast<double>(spoofPerHour) / 3600.0) * tSessionSchc;

        // Draw Poisson via Knuth algorithm
        auto drawPoisson = [&](double lam) -> uint32_t {
            if (lam <= 0.0)
            {
                return 0;
            }
            if (lam > 50.0)
            {
                // Normal approx for large lambda
                double u1 = std::max(1e-12, rng->GetValue(0.0, 1.0));
                double u2 = rng->GetValue(0.0, 1.0);
                double z = std::sqrt(-2.0 * std::log(u1)) * std::cos(2.0 * M_PI * u2);
                return static_cast<uint32_t>(std::max(0.0, std::round(lam + std::sqrt(lam) * z)));
            }
            double L = std::exp(-lam);
            uint32_t k = 0;
            double p = 1.0;
            do
            {
                k++;
                p *= rng->GetValue(0.0, 1.0);
            } while (p > L);
            return k - 1;
        };

        uint32_t nSpoofDrift = drawPoisson(lambdaDrift);
        uint32_t nSpoofSchc = drawPoisson(lambdaSchc);

        // 1) PQ-DRIFT: every spoofed frame is tested against real 4-byte OpenSSL HMAC-SHA256
        bool driftCorrupted = false;
        for (uint32_t s = 0; s < nSpoofDrift; ++s)
        {
            driftSpoofChecked++;
            uint16_t fakeSid = static_cast<uint16_t>(s & 0xFF);
            fakeSym[0] = static_cast<uint8_t>(tr ^ s);
            uint32_t realMac =
                rlnc::ComputeMac4(epochKey.data(), 1, fakeSid, fakeSym.data(), sD);
            uint32_t forgedMac = static_cast<uint32_t>(rng->GetInteger(0, 0xFFFFFFFFu));
            if (forgedMac == realMac)
            {
                driftCorrupted = true;
            }
            else
            {
                driftSpoofRejected++;
            }
        }
        if (!driftCorrupted)
        {
            driftSuccess++;
        }
        else
        {
            driftWastedSec += K_drift * tPkt;
        }

        // 2) Unauthenticated SCHC: any spoofed fragment accepted into reassembly window corrupts it
        if (nSpoofSchc == 0)
        {
            schcSuccess++;
        }
        else
        {
            // Entire K_schc fragment reassembly fails MIC at end -> wastes full handshake airtime!
            schcWastedSec += K_schc * tPkt;
        }
    }

    std::cout << "DCE," << scheme << "," << sf << "," << spoofPerHour << "," << seed << ","
              << std::fixed << std::setprecision(3) << (100.0 * driftSuccess / nTrials) << ","
              << (driftWastedSec / nTrials) << "," << (100.0 * schcSuccess / nTrials) << ","
              << (schcWastedSec / nTrials) << "," << driftSpoofChecked << "," << driftSpoofRejected
              << "\n";

    OQS_KEM_free(kem);
    return 0;
}

// ============================================================================
// 10. MAIN
// ============================================================================
int
main(int argc, char* argv[])
{
    rlnc::Init();
    OQS_init();

    std::string experiment = "aloha";
    std::string protocol = "pq_drift_mode_d";
    std::string scheme = "ML-KEM-512";
    std::string radio = "SX1262";
    std::string mode = "mode_d";
    uint32_t sf = 7;
    uint32_t nNodes = 100;
    uint32_t nProbes = 20;
    uint32_t seed = 1;
    uint32_t spoofPerHour = 100;
    double per = 0.10;
    bool printSamples = false;

    CommandLine cmd(__FILE__);
    cmd.AddValue("experiment", "aloha | energy | gateway_dl | adr | dce", experiment);
    cmd.AddValue("protocol", "pq_drift_mode_d | pq_drift_mode_a | schc_arq | baseline_blocking", protocol);
    cmd.AddValue("scheme", "ML-KEM-512 | ML-KEM-1024", scheme);
    cmd.AddValue("radio", "SX1262 | SX1276", radio);
    cmd.AddValue("mode", "baseline | mode_d | mode_a_piggy | mode_a_telem_only", mode);
    cmd.AddValue("sf", "Spreading factor (7 or 12)", sf);
    cmd.AddValue("nNodes", "Number of end devices", nNodes);
    cmd.AddValue("nProbes", "Number of rekeying probe devices", nProbes);
    cmd.AddValue("seed", "RNG run number", seed);
    cmd.AddValue("per", "Channel packet error rate (0.0..0.3)", per);
    cmd.AddValue("spoofPerHour", "Spoofed fragments per hour (DCE experiment)", spoofPerHour);
    cmd.AddValue("printSamples", "Print per-handshake CDF samples", printSamples);
    cmd.Parse(argc, argv);

    int rc = 0;
    if (experiment == "aloha")
    {
        rc = RunAlohaExperiment(protocol, scheme, sf, nNodes, per, nProbes, seed, printSamples);
    }
    else if (experiment == "energy")
    {
        rc = RunEnergyExperiment(radio, scheme, sf, mode, per, seed);
    }
    else if (experiment == "gateway_dl")
    {
        rc = RunGatewayDlExperiment();
    }
    else if (experiment == "adr")
    {
        rc = RunAdrExperiment(scheme, nNodes, per, seed);
    }
    else if (experiment == "dce")
    {
        rc = RunDceExperiment(scheme, sf, spoofPerHour, seed);
    }
    else
    {
        std::cerr << "Unknown experiment: " << experiment << "\n";
        rc = 1;
    }

    OQS_destroy();
    return rc;
}
