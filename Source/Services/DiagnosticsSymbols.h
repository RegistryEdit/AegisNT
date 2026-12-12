#pragma once
#include "KernelDiagnosticsService.h"
#include "DbgHelpSession.h"
#include "../Core/Runtime/RuntimePaths.h"
#include <dbghelp.h>
#include <QCoreApplication>
#include <QDir>
#include <QStringList>
#include <cstring>
#pragma comment(lib, "dbghelp.lib")

namespace AegisNT {
class DiagnosticsSymbols {
public:
    DiagnosticsSymbols() : Session(reinterpret_cast<HANDLE>(this)) {}
    ~DiagnosticsSymbols() {
        std::lock_guard Lock(DbgHelpMutex());
        if (Initialized) SymCleanup(Session);
    }
    DiagnosticsSymbols(const DiagnosticsSymbols&) = delete;
    DiagnosticsSymbols& operator=(const DiagnosticsSymbols&) = delete;
    bool Initialize() {
        if (Initialized) return true;
        const QString Cache = QDir(AegisRuntimeDirPath()).filePath("Data/SymbolCache");
        QDir().mkpath(Cache);
        const QString Search = qEnvironmentVariable("AegisDiagnosticsSymbolPath", "srv*" + Cache + "*https://msdl.microsoft.com/download/symbols");
        SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_FAIL_CRITICAL_ERRORS | SYMOPT_EXACT_SYMBOLS);
        Initialized = SymInitializeW(Session, reinterpret_cast<PCWSTR>(Search.utf16()), FALSE) != FALSE;
        return Initialized;
    }
    QString LoadKernel(const AegisDiagnostics::KernelIdentity& Identity) {
        std::lock_guard Lock(DbgHelpMutex());
        if (Verified && std::memcmp(&LoadedIdentity, &Identity, sizeof(Identity)) == 0) return {};
        if (!Initialize()) return QString("DbgHelp initialization failed (%1)").arg(GetLastError());
        if (Base) SymUnloadModule64(Session, Base);
        Verified = false; Base = Identity.Base;
        WCHAR Directory[MAX_PATH]{}; GetSystemDirectoryW(Directory, MAX_PATH);
        const auto Path = (QString::fromWCharArray(Directory) + "/ntoskrnl.exe").toStdWString();
        if (!SymLoadModuleExW(Session, nullptr, Path.c_str(), L"nt", Base, Identity.ImageSize, nullptr, 0))
            return QString("Kernel symbols unavailable (%1)").arg(GetLastError());
        // 类型查找会在比较 PDB 标识之前强制执行延迟加载。
        FindType("_EPROCESS");
        IMAGEHLP_MODULEW64 Module{}; Module.SizeOfStruct = sizeof(Module);
        if (!SymGetModuleInfoW64(Session, Base, &Module) || !Identity.PdbAge ||
            Module.PdbAge != Identity.PdbAge || std::memcmp(&Module.PdbSig70, Identity.PdbGuid, 16) != 0)
            return "Kernel PDB GUID/Age mismatch or symbols unavailable";
        LoadedIdentity = Identity; Verified = true;
        return {};
    }
    QString Resolve(quint64 Address) {
        std::lock_guard Lock(DbgHelpMutex());
        if (!Initialized) return {};
        alignas(SYMBOL_INFOW) char Buffer[sizeof(SYMBOL_INFOW) + MAX_SYM_NAME * sizeof(WCHAR)]{};
        auto Symbol = reinterpret_cast<SYMBOL_INFOW*>(Buffer);
        Symbol->SizeOfStruct = sizeof(SYMBOL_INFOW); Symbol->MaxNameLen = MAX_SYM_NAME;
        DWORD64 Displacement = 0;
        if (!SymFromAddrW(Session, Address, &Displacement, Symbol)) return {};
        return QString::fromWCharArray(Symbol->Name) + "+" + DiagnosticsHex(Displacement);
    }
    AegisDiagnostics::LayoutProfile Layout(const AegisDiagnostics::KernelIdentity& Identity) {
        using namespace AegisDiagnostics;
        std::lock_guard Lock(DbgHelpMutex());
        LayoutProfile Profile{}; Profile.Size = sizeof(Profile); Profile.Version = ProtocolVersion; Profile.Identity = Identity;
        for (auto& Field : Profile.Fields) Field.Offset = MissingOffset;
        if (!Verified) return Profile;
        const auto Set = [&](FieldId Id, const char* Type, std::initializer_list<const char*> Paths) {
            for (auto Path : Paths) {
                auto Field = FindField(Type, Path);
                if (Field.Offset != MissingOffset) { Profile.Fields[Id] = Field; break; }
            }
        };
        Set(ProcessVadRoot, "_EPROCESS", {"VadRoot"});
        Set(ProcessAddressLock, "_EPROCESS", {"AddressCreationLock"});
        Set(TreeRoot, "_RTL_AVL_TREE", {"Root"});
        Set(VadTreeNode, "_MMVAD_SHORT", {"VadNode"});
        Set(NodeLeft, "_RTL_BALANCED_NODE", {"Left"}); Set(NodeRight, "_RTL_BALANCED_NODE", {"Right"});
        Set(VadStart, "_MMVAD_SHORT", {"StartingVpn"}); Set(VadEnd, "_MMVAD_SHORT", {"EndingVpn"});
        Set(VadStartHigh, "_MMVAD_SHORT", {"StartingVpnHigh"}); Set(VadEndHigh, "_MMVAD_SHORT", {"EndingVpnHigh"});
        Set(VadProtection, "_MMVAD_SHORT", {"u.VadFlags.Protection"});
        Set(VadPrivate, "_MMVAD_SHORT", {"u.VadFlags.PrivateMemory"});
        Set(VadType, "_MMVAD_SHORT", {"u.VadFlags.VadType"});
        Set(VadCommit, "_MMVAD_SHORT", {"u1.VadFlags1.CommitCharge"});
        Set(VadCommitHigh, "_MMVAD_SHORT", {"CommitChargeHigh"});
        // 完整的 ZZKEEP0008080000ZZ 结构会扩展 ZZKEEP0008080001ZZ；若 Core 字段位置发生移动则拒绝该布局。
        auto Core = FindField("_MMVAD", "Core");
        if (Core.Offset == 0) Set(VadSubsection, "_MMVAD", {"Subsection"});
        Set(SubsectionControlArea, "_SUBSECTION", {"ControlArea"});
        Set(ControlAreaFile, "_CONTROL_AREA", {"FilePointer.Value"});
        Set(SectionControlArea, "_SECTION", {"u1.ControlArea", "ControlArea"});
        Set(AlpcOwner, "_ALPC_PORT", {"OwnerProcess"});
        Set(AlpcLock, "_ALPC_PORT", {"PortObjectLock"});
        Set(AlpcCommunication, "_ALPC_PORT", {"CommunicationInfo"});
        Set(CommunicationTable, "_ALPC_COMMUNICATION_INFO", {"HandleTable"});
        Set(CommunicationTableLock, "_ALPC_HANDLE_TABLE", {"Lock"});
        Set(ConnectionPort, "_ALPC_COMMUNICATION_INFO", {"ConnectionPort"});
        Set(ServerPort, "_ALPC_COMMUNICATION_INFO", {"ServerCommunicationPort"});
        Set(ClientPort, "_ALPC_COMMUNICATION_INFO", {"ClientCommunicationPort"});
        return Profile;
    }
private:
    ULONG FindType(const char* Name) {
        alignas(SYMBOL_INFOW) char Buffer[sizeof(SYMBOL_INFOW) + MAX_SYM_NAME * sizeof(WCHAR)]{};
        auto Symbol = reinterpret_cast<SYMBOL_INFOW*>(Buffer);
        Symbol->SizeOfStruct = sizeof(SYMBOL_INFOW); Symbol->MaxNameLen = MAX_SYM_NAME;
        return SymGetTypeFromNameW(Session, Base, QString::fromLatin1(Name).toStdWString().c_str(), Symbol) ? Symbol->TypeIndex : 0;
    }
    AegisDiagnostics::LayoutField FindField(const char* Name, const char* Path) {
        using namespace AegisDiagnostics;
        LayoutField Result{MissingOffset, 0, 0, 0};
        ULONG Type = FindType(Name), Offset = 0;
        const QStringList Parts = QString::fromLatin1(Path).split('.');
        for (int Part = 0; Type && Part < Parts.size(); ++Part) {
            ULONG Count = 0;
            if (!SymGetTypeInfo(Session, Base, Type, TI_GET_CHILDRENCOUNT, &Count) || Count > 8192) return Result;
            std::vector<ULONG> Storage((sizeof(TI_FINDCHILDREN_PARAMS) + Count * sizeof(ULONG) + 3) / 4);
            auto Children = reinterpret_cast<TI_FINDCHILDREN_PARAMS*>(Storage.data());
            Children->Count = Count; Children->Start = 0;
            if (!SymGetTypeInfo(Session, Base, Type, TI_FINDCHILDREN, Children)) return Result;
            bool Found = false;
            for (ULONG Index = 0; Index < Count; ++Index) {
                WCHAR* ChildName = nullptr; const ULONG Child = Children->ChildId[Index];
                if (!SymGetTypeInfo(Session, Base, Child, TI_GET_SYMNAME, &ChildName)) continue;
                const bool Match = Parts[Part] == QString::fromWCharArray(ChildName);
                LocalFree(ChildName); if (!Match) continue;
                ULONG MemberOffset = 0, MemberType = 0;
                if (!SymGetTypeInfo(Session, Base, Child, TI_GET_OFFSET, &MemberOffset) ||
                    !SymGetTypeInfo(Session, Base, Child, TI_GET_TYPEID, &MemberType)) return Result;
                Offset += MemberOffset; Type = MemberType; Found = true;
                if (Part + 1 == Parts.size()) {
                    ULONG64 Size = 0; ULONG BitPosition = 0;
                    if (!SymGetTypeInfo(Session, Base, MemberType, TI_GET_LENGTH, &Size) || Size > 0x4000) return Result;
                    Result = {Offset, static_cast<ULONG>(Size), 0, 0};
                    if (SymGetTypeInfo(Session, Base, Child, TI_GET_BITPOSITION, &BitPosition)) {
                        ULONG64 Bits = 0;
                        if (!SymGetTypeInfo(Session, Base, Child, TI_GET_LENGTH, &Bits) || Bits > 64) return {MissingOffset,0,0,0};
                        Result.BitPosition = BitPosition; Result.BitLength = static_cast<ULONG>(Bits);
                    }
                    return ValidateField(Result) ? Result : LayoutField{MissingOffset,0,0,0};
                }
                break;
            }
            if (!Found) break;
        }
        return Result;
    }
    AegisDiagnostics::KernelIdentity LoadedIdentity{};
    HANDLE Session;
    DWORD64 Base = 0;
    bool Initialized = false, Verified = false;
};
}
