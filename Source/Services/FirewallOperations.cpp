#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <fwpmu.h>
#include "SystemOperations.h"
#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QJsonDocument>
#include <QHostAddress>
#include <QUuid>
#include <QLockFile>
#include <QSet>
#pragma comment(lib, "Fwpuclnt.lib")
#pragma comment(lib, "Rpcrt4.lib")

namespace AegisNT::SystemDetail {
namespace {
const GUID SubLayer = {0x8319f06e,0xfac2,0x4df2,{0xb4,0x13,0x9a,0x63,0x5c,0x88,0x24,0xe0}};
const GUID *Layers[]{&FWPM_LAYER_ALE_AUTH_CONNECT_V4, &FWPM_LAYER_ALE_AUTH_RECV_ACCEPT_V4,
    &FWPM_LAYER_ALE_AUTH_CONNECT_V6, &FWPM_LAYER_ALE_AUTH_RECV_ACCEPT_V6};
struct Engine {
    HANDLE Value = nullptr; DWORD Error = 0;
    Engine() { Error = FwpmEngineOpen0(nullptr, RPC_C_AUTHN_WINNT, nullptr, nullptr, &Value); }
    ~Engine() { if (Value) FwpmEngineClose0(Value); }
};
QString RulesPath() { return QDir(OperationLogDirectory()).filePath("FirewallRules.json"); }
QJsonArray ReadRules(QString &Error) {
    QFile F(RulesPath()); if (!F.exists()) return {};
    if (!F.open(QIODevice::ReadOnly) || F.size() > (4 << 20)) { Error = "Cannot read firewall rules"; return {}; }
    QJsonParseError Parse; const auto D = QJsonDocument::fromJson(F.readAll(), &Parse);
    if (Parse.error != QJsonParseError::NoError || !D.isArray()) { Error = "Invalid firewall configuration"; return {}; }
    return D.array();
}
GUID FilterKey(const QString &Id, int Layer) {
    const QUuid U = QUuid::createUuidV5(QUuid("8319f06e-fac2-4df2-b413-9a635c8824e0"), QUuid(Id).toRfc4122() + QByteArray::number(Layer));
    GUID G{U.data1, U.data2, U.data3, {}}; memcpy(G.Data4, U.data4, 8); return G;
}
QString Validate(const QJsonObject &R) {
    if (QUuid(R.value("id").toString()).isNull() || R.value("name").toString().trimmed().isEmpty()) return "Rule ID and name are required";
    const QString Action = R.value("action").toString(), Protocol = R.value("protocol").toString(), Direction = R.value("direction").toString();
    if (Action != "block" && Action != "permit") return "Invalid action";
    if (Protocol != "any" && Protocol != "tcp" && Protocol != "udp") return "Invalid protocol";
    if (Direction != "both" && Direction != "out" && Direction != "in") return "Invalid direction";
    for (auto Field : {"localPort", "remotePort"}) {
        bool Ok = false; const auto Port = R.value(Field).toVariant().toString().toUInt(&Ok);
        if (!Ok || Port > 65535) return "Ports must be 0-65535";
        if (Port && Protocol == "any") return "Select tcp or udp when specifying ports";
    }
    const QString Cidr = R.value("cidr").toString();
    if (!Cidr.isEmpty()) {
        const auto Subnet = QHostAddress::parseSubnet(Cidr); if (Subnet.first.isNull() || Subnet.second < 0) return "Invalid remote CIDR";
    }
    if (!R.value("enabled").isBool()) return "enabled must be boolean";
    if (R.value("application").toString().contains(QChar(0)) || R.value("name").toString().contains(QChar(0))) return "Embedded NUL in rule";
    return {};
}
DWORD Remove(Engine &E, const QString &Id) {
    for (int I = 0; I < 4; ++I) {
        const auto Key = FilterKey(Id, I); FWPM_FILTER0 *F = nullptr;
        DWORD Status = FwpmFilterGetByKey0(E.Value, &Key, &F);
        if (Status == FWP_E_FILTER_NOT_FOUND) continue;
        if (Status) return Status;
        const bool Ours = memcmp(&F->subLayerKey, &SubLayer, sizeof(GUID)) == 0;
        FwpmFreeMemory0(reinterpret_cast<void **>(&F));
        if (!Ours) return ERROR_ACCESS_DENIED;
        Status = FwpmFilterDeleteByKey0(E.Value, &Key); if (Status) return Status;
    }
    return ERROR_SUCCESS;
}
DWORD Add(Engine &E, const QJsonObject &R) {
    if (!R.value("enabled").toBool()) return ERROR_SUCCESS;
    const QString Application = R.value("application").toString(); FWP_BYTE_BLOB *AppId = nullptr;
    if (!Application.isEmpty()) {
        const auto Status = FwpmGetAppIdFromFileName0(reinterpret_cast<LPCWSTR>(Application.utf16()), &AppId); if (Status) return Status;
    }
    const auto Cidr = R.value("cidr").toString(); const auto Subnet = QHostAddress::parseSubnet(Cidr);
    const QString Direction = R.value("direction").toString(), Name = R.value("name").toString();
    DWORD Status = ERROR_SUCCESS;
    for (int I = 0; I < 4; ++I) {
        const bool V6 = I >= 2, In = (I & 1) != 0;
        if ((In && Direction == "out") || (!In && Direction == "in")) continue;
        if (!Cidr.isEmpty() && V6 != (Subnet.first.protocol() == QAbstractSocket::IPv6Protocol)) continue;
        FWPM_FILTER_CONDITION0 C[5]{}; UINT32 Count = 0;
        auto Integer = [&](const GUID &Field, FWP_DATA_TYPE Type, UINT32 Value) {
            C[Count].fieldKey = Field; C[Count].matchType = FWP_MATCH_EQUAL; C[Count].conditionValue.type = Type;
            if (Type == FWP_UINT8) C[Count].conditionValue.uint8 = static_cast<UINT8>(Value);
            else C[Count].conditionValue.uint16 = static_cast<UINT16>(Value);
            ++Count;
        };
        const auto Protocol = R.value("protocol").toString();
        if (Protocol != "any") Integer(FWPM_CONDITION_IP_PROTOCOL, FWP_UINT8, Protocol == "tcp" ? 6 : 17);
        const uint Local = R.value("localPort").toVariant().toUInt(), Remote = R.value("remotePort").toVariant().toUInt();
        if (Local) Integer(FWPM_CONDITION_IP_LOCAL_PORT, FWP_UINT16, Local);
        if (Remote) Integer(FWPM_CONDITION_IP_REMOTE_PORT, FWP_UINT16, Remote);
        FWP_V4_ADDR_AND_MASK V4{}; FWP_V6_ADDR_AND_MASK Ip6{};
        if (!Cidr.isEmpty()) {
            auto &Condition = C[Count++]; Condition.fieldKey = FWPM_CONDITION_IP_REMOTE_ADDRESS; Condition.matchType = FWP_MATCH_EQUAL;
            if (V6) {
                const auto Bytes = Subnet.first.toIPv6Address(); memcpy(Ip6.addr, Bytes.c, 16); Ip6.prefixLength = static_cast<UINT8>(Subnet.second);
                Condition.conditionValue.type = FWP_V6_ADDR_MASK; Condition.conditionValue.v6AddrMask = &Ip6;
            } else {
                V4.mask = Subnet.second ? (0xffffffffu << (32 - Subnet.second)) : 0;
                V4.addr = Subnet.first.toIPv4Address() & V4.mask;
                Condition.conditionValue.type = FWP_V4_ADDR_MASK; Condition.conditionValue.v4AddrMask = &V4;
            }
        }
        if (AppId) { auto &Condition = C[Count++]; Condition.fieldKey = FWPM_CONDITION_ALE_APP_ID; Condition.matchType = FWP_MATCH_EQUAL; Condition.conditionValue.type = FWP_BYTE_BLOB_TYPE; Condition.conditionValue.byteBlob = AppId; }
        FWPM_FILTER0 F{}; F.filterKey = FilterKey(R.value("id").toString(), I); F.subLayerKey = SubLayer; F.layerKey = *Layers[I];
        F.displayData.name = const_cast<LPWSTR>(reinterpret_cast<LPCWSTR>(Name.utf16()));
        F.flags = FWPM_FILTER_FLAG_PERSISTENT; F.weight.type = FWP_EMPTY;
        F.action.type = R.value("action") == "permit" ? FWP_ACTION_PERMIT : FWP_ACTION_BLOCK;
        F.numFilterConditions = Count; F.filterCondition = C;
        Status = FwpmFilterAdd0(E.Value, &F, nullptr, nullptr); if (Status) break;
    }
    if (AppId) FwpmFreeMemory0(reinterpret_cast<void **>(&AppId));
    return Status;
}
}
QJsonArray FirewallRules() {
    QString Error; const auto Config = ReadRules(Error); QJsonArray Rows; Engine E;
    if (!Error.isEmpty()) return {QJsonObject{{"key", "configuration"}, {"error", Error}}};
    if (E.Error) Rows.append(QJsonObject{{"key", "engine"}, {"error", qint64(E.Error)}, {"source", "WFP"}});
    for (const auto &V : Config) {
        auto R = V.toObject(); const QString Id = R.value("id").toString(); int Installed = 0;
        if (const auto Invalid = Validate(R); !Invalid.isEmpty()) { Rows.append(QJsonObject{{"key", Id}, {"error", Invalid}}); continue; }
        if (!E.Error) for (int I = 0; I < 4; ++I) {
            const auto Key = FilterKey(Id, I); FWPM_FILTER0 *F = nullptr;
            if (!FwpmFilterGetByKey0(E.Value, &Key, &F)) {
                if (!memcmp(&F->subLayerKey, &SubLayer, sizeof(GUID)) && !memcmp(&F->layerKey, Layers[I], sizeof(GUID))) ++Installed;
                FwpmFreeMemory0(reinterpret_cast<void **>(&F));
            }
        }
        const int Expected = R.value("enabled").toBool() ? (R.value("direction") == "both" ? 2 : 1) * (R.value("cidr").toString().isEmpty() ? 2 : 1) : 0;
        QJsonObject Row{{"key", Id}, {"rule", R}, {"installedFilters", Installed}, {"expectedFilters", Expected}, {"source", "AegisNT managed WFP rules"}};
        if (!E.Error && Installed != Expected) Row["error"] = "Managed filter count differs from saved rule";
        Rows.append(Row);
    }
    return Rows;
}
OperationItemResult ManageFirewall(const OperationSelection &S, OperationTask &Task) {
    OperationItemResult Result; Result.Method = "firewall." + S.ModeId; Result.Stage = "Validate"; Result.State = "Failed";
    QDir().mkpath(OperationLogDirectory()); QLockFile Lock(RulesPath() + ".lock");
    if (!Lock.tryLock(0)) { Result.Detail = "Another firewall operation is running"; return Result; }
    QString Error; const auto Old = ReadRules(Error); if (!Error.isEmpty()) { Result.Detail = Error; return Result; }
    QSet<QUuid> OldIds;
    for (const auto &V : Old) {
        const QUuid Id(V.toObject().value("id").toString());
        if (Id.isNull() || OldIds.contains(Id)) { Result.Detail = "Invalid or duplicate stored rule ID; configuration retained"; return Result; }
        OldIds.insert(Id);
    }
    QJsonArray Desired = Old;
    if (S.ModeId == "import") {
        const auto Input = ReadSystemArtifact(S.Parameters.value("input").toString(), &Error);
        if (Input.value("domain") != "network" || Input.value("cancelled").toBool() || !Input.value("records").isArray()) { Result.Detail = "Select a network rule snapshot"; return Result; }
        Desired = {}; for (const auto &V : Input.value("records").toArray()) {
            const auto Row = V.toObject(); if (!Row.contains("rule")) { Result.Detail = "Snapshot contains source errors"; return Result; }
            Desired.append(Row.value("rule"));
        }
    } else {
        QJsonObject Rule = QJsonObject::fromVariantMap(S.Parameters); QString Id = Rule.value("id").toString();
        if (Id.isEmpty() && S.ModeId == "configure") Id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        Rule["id"] = Id; Result.Target = Id; bool Found = false;
        for (int I = 0; I < Desired.size(); ++I) if (Desired[I].toObject().value("id") == Id) {
            Found = true;
            if (S.ModeId == "remove") Desired.removeAt(I); else Desired[I] = Rule;
            break;
        }
        if (!Found) { if (S.ModeId == "remove") { Result.Detail = "Rule ID not found"; return Result; } Desired.append(Rule); }
    }
    QSet<QUuid> Ids;
    if (Desired.size() > 512) { Result.Detail = "Rule limit is 512"; return Result; }
    for (const auto &V : Desired) {
        const auto R = V.toObject(); Error = Validate(R);
        if (!Error.isEmpty() || Ids.contains(QUuid(R.value("id").toString()))) { Result.Detail = Error.isEmpty() ? "Duplicate rule ID" : Error; return Result; }
        Ids.insert(QUuid(R.value("id").toString()));
    }
    const auto Backup = CollectSystemSnapshot("network", {}, &Task);
    const auto BackupPath = WriteSystemArtifact("network", Backup, &Error);
    if (BackupPath.isEmpty()) { Result.Detail = Error; return Result; }
    Result.Data["backup"] = BackupPath;
    QSaveFile File(RulesPath()); const auto Data = QJsonDocument(Desired).toJson();
    if (!File.open(QIODevice::WriteOnly) || File.write(Data) != Data.size()) { Result.Detail = File.errorString(); return Result; }
    Engine E; if (E.Error) { Result.Win32Error = E.Error; return Result; }
    DWORD Status = FwpmTransactionBegin0(E.Value, 0); if (Status) { Result.Win32Error = Status; return Result; }
    FWPM_SUBLAYER0 Sub{}; Sub.subLayerKey = SubLayer; Sub.flags = FWPM_SUBLAYER_FLAG_PERSISTENT;
    Sub.displayData.name = const_cast<LPWSTR>(L"AegisNT managed application rules");
    Status = FwpmSubLayerAdd0(E.Value, &Sub, nullptr); if (Status == FWP_E_ALREADY_EXISTS) Status = ERROR_SUCCESS;
    for (const auto &V : Old) { if (Status || Task.IsCancelled()) break; Status = Remove(E, V.toObject().value("id").toString()); }
    for (const auto &V : Desired) { if (Status || Task.IsCancelled()) break; Status = Add(E, V.toObject()); }
    if (Status || Task.IsCancelled()) { FwpmTransactionAbort0(E.Value); Result.Win32Error = Status; Result.State = Task.IsCancelled() ? "Cancelled" : "Failed"; return Result; }
    Status = FwpmTransactionCommit0(E.Value);
    if (Status) { FwpmTransactionAbort0(E.Value); Result.Win32Error = Status; return Result; }
    if (!File.commit()) {
        Result.Detail = "Configuration save failed: " + File.errorString();
        DWORD Rollback = FwpmTransactionBegin0(E.Value, 0);
        if (!Rollback) {
            for (const auto &V : Desired) { Rollback = Remove(E, V.toObject().value("id").toString()); if (Rollback) break; }
            if (!Rollback) for (const auto &V : Old) { Rollback = Add(E, V.toObject()); if (Rollback) break; }
            if (!Rollback) Rollback = FwpmTransactionCommit0(E.Value);
            if (Rollback) FwpmTransactionAbort0(E.Value);
        }
        Result.Data["rollbackError"] = qint64(Rollback);
        Result.State = Rollback ? "Applied; persistence and rollback failed" : "Save failed; previous WFP configuration restored";
        return Result;
    }
    Result.Succeeded = true; Result.State = "Applied"; Result.Data["rules"] = Desired.size(); Result.FinalPath = RulesPath(); return Result;
}
}
