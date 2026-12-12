#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "Workbench.h"
#include "ProcessDebugger.h"
#include "../../../Drivers/Ring0Core/Include/Protocol/MemoryWorkbench.h"
#include <Windows.h>
#include <TlHelp32.h>
#include <QMutexLocker>
#include <limits>

namespace AegisNT::Workbench {
namespace {
QString winError(const QString &what, DWORD code = GetLastError()) { return QString("%1 (Windows error %2)").arg(what).arg(code); }
quint64 created(HANDLE h) { FILETIME c,e,k,u; return GetProcessTimes(h,&c,&e,&k,&u) ? quint64(c.dwHighDateTime)<<32|c.dwLowDateTime : 0; }
bool readable(DWORD p) { return !(p&PAGE_GUARD) && (p&(PAGE_READONLY|PAGE_READWRITE|PAGE_WRITECOPY|PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY)); }
class MemoryService final : public IMemoryWorkbenchService {
public:
    explicit MemoryService(bool test):Native(test),Debugger(*this){}
    ~MemoryService() override {detach();}
    QJsonArray processes(QString &error) override {
        QJsonArray out;auto snap=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
        if(snap==INVALID_HANDLE_VALUE){error=winError("Process enumeration failed");return out;}
        PROCESSENTRY32W p{sizeof(p)};if(Process32FirstW(snap,&p))do{if(p.th32ProcessID)out.append(QJsonObject{{"pid",qint64(p.th32ProcessID)},{"name",QString::fromWCharArray(p.szExeFile)}});}while(Process32NextW(snap,&p));CloseHandle(snap);return out;
    }
    bool attach(quint32 pid,QString &error) override {
        detach(); QMutexLocker lock(&Mutex);
        Process=OpenProcess(PROCESS_QUERY_INFORMATION|SYNCHRONIZE|(Native?PROCESS_VM_READ|PROCESS_VM_WRITE|PROCESS_VM_OPERATION:0),FALSE,pid);
        if(!Process){error=winError("Cannot open process");return false;}
        Id.pid=pid;Id.created=created(Process);Id.generation=++Generation;
        USHORT guest=0,native=0;
        if(!Id.created || !IsWow64Process2(Process,&guest,&native) || (guest!=IMAGE_FILE_MACHINE_I386 && guest!=IMAGE_FILE_MACHINE_UNKNOWN) || (guest==IMAGE_FILE_MACHINE_UNKNOWN&&native!=IMAGE_FILE_MACHINE_AMD64)){error="Unsupported target architecture or unavailable process identity.";close();return false;}
        Id.pointerSize=guest==IMAGE_FILE_MACHINE_I386?4:8;
        WCHAR path[32768];DWORD length=32768;if(QueryFullProcessImageNameW(Process,0,path,&length))Id.name=QString::fromWCharArray(path,length).section('\\',-1);
        if(!Native){Device=CreateFileW(L"\\\\.\\AegisCore",GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr);if(Device==INVALID_HANDLE_VALUE){error=winError("Ring0Core is unavailable; load the updated driver");close();return false;}
            MEMORY_WORKBENCH_REQUEST req{sizeof(req),MEMORY_WORKBENCH_VERSION,MW_QUERY,pid,Id.created,0,0,0};MEMORY_WORKBENCH_REPLY reply{};if(!io(req,{},reply,nullptr,error)||reply.Status<0){if(error.isEmpty())error=QString("Ring0Core workbench protocol rejected the target: 0x%1").arg(quint32(reply.Status),8,16,QChar('0'));close();return false;}}
        return true;
    }
    void detach() override {Debugger.shutdown();QMutexLocker lock(&Mutex);close();}
    Target target() const override {QMutexLocker lock(&Mutex);return Id;}
    bool alive() const override {QMutexLocker lock(&Mutex);return valid();}
    QVector<Region> regions(QString &error) override {
        QMutexLocker lock(&Mutex);QVector<Region> out;if(!valid()){error="Target exited or is disconnected.";return out;}
        for(Address a=0;;){MEMORY_WORKBENCH_REPLY reply{};
            if(Native){MEMORY_BASIC_INFORMATION b{};if(!VirtualQueryEx(Process,reinterpret_cast<void*>(a),&b,sizeof(b)))break;reply.Base=quint64(b.BaseAddress);reply.RegionSize=b.RegionSize;reply.State=b.State;reply.Protection=b.Protect;reply.Type=b.Type;}
            else {MEMORY_WORKBENCH_REQUEST req{sizeof(req),MEMORY_WORKBENCH_VERSION,MW_QUERY,Id.pid,Id.created,a,0,0};if(!io(req,{},reply,nullptr,error))break;if(reply.Status<0){if(quint32(reply.Status)!=0xc000000d && quint32(reply.Status)!=0xc0000141)error=QString("Region query failed: 0x%1").arg(quint32(reply.Status),8,16,QChar('0'));break;}}
            if(reply.State==MEM_COMMIT){Region r{reply.Base,reply.RegionSize,reply.Protection,reply.Type};r.readable=readable(r.protection);r.writable=!(r.protection&PAGE_GUARD)&&(r.protection&(PAGE_READWRITE|PAGE_WRITECOPY|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY));r.executable=r.protection&(PAGE_EXECUTE|PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY);out.append(r);}
            if(!reply.RegionSize||reply.Base+reply.RegionSize<=a)break;a=reply.Base+reply.RegionSize;if(Id.pointerSize==4&&a>=0x100000000ULL)break;
        }return out;
    }
    QVector<Module> modules(QString &error) override {
        const auto id=target();QVector<Module> out;if(!id.pid){error="No process is connected.";return out;}
        auto snap=CreateToolhelp32Snapshot(TH32CS_SNAPMODULE|TH32CS_SNAPMODULE32,id.pid);if(snap==INVALID_HANDLE_VALUE){error=winError("Module enumeration failed");return out;}MODULEENTRY32W m{sizeof(m)};
        if(Module32FirstW(snap,&m))do{out.append({QString::fromWCharArray(m.szModule),QString::fromWCharArray(m.szExePath),quint64(m.modBaseAddr),m.modBaseSize});}while(Module32NextW(snap,&m));CloseHandle(snap);return out;
    }
    Transfer read(Address a,quint64 n) override {return transfer(a,n,{},false);}
    Transfer write(Address a,const QByteArray &b) override {return transfer(a,b.size(),b,true);}
    Address allocate(quint64 n,Address nearAddress,QString &error) override {
        QMutexLocker lock(&Mutex);if(!valid()||!n||n>0x40000000){error="Invalid allocation request.";return 0;}
        if(Native){auto p=VirtualAllocEx(Process,reinterpret_cast<void*>(nearAddress),n,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE);if(!p&&nearAddress)p=VirtualAllocEx(Process,nullptr,n,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE);if(!p)error=winError("Allocation failed");return quint64(p);}
        MEMORY_WORKBENCH_REQUEST request{sizeof(request),MEMORY_WORKBENCH_VERSION,MW_ALLOCATE,Id.pid,Id.created,nearAddress,ULONG(n),0};MEMORY_WORKBENCH_REPLY reply{};
        if(!io(request,{},reply,nullptr,error)||reply.Status<0){if(error.isEmpty())error=QString("Ring0Core allocation failed: 0x%1").arg(quint32(reply.Status),8,16,QChar('0'));return 0;}return reply.Base;
    }
    bool release(Address a,QString &error) override {
        QMutexLocker lock(&Mutex);if(!valid()){error="Target exited.";return false;}if(Native){if(VirtualFreeEx(Process,reinterpret_cast<void*>(a),0,MEM_RELEASE))return true;error=winError("Release failed");return false;}
        MEMORY_WORKBENCH_REQUEST request{sizeof(request),MEMORY_WORKBENCH_VERSION,MW_RELEASE,Id.pid,Id.created,a,0,0};MEMORY_WORKBENCH_REPLY reply{};
        if(io(request,{},reply,nullptr,error)&&reply.Status>=0)return true;if(error.isEmpty())error=QString("Ring0Core release failed: 0x%1").arg(quint32(reply.Status),8,16,QChar('0'));return false;
    }
    bool protect(Address a,quint64 n,quint32 p,quint32 &old,QString &error) override {
        QMutexLocker lock(&Mutex);if(!valid()){error="Target exited.";return false;}if(Native){DWORD o=0;if(VirtualProtectEx(Process,reinterpret_cast<void*>(a),n,p,&o)){old=o;return true;}error=winError("Protection change failed");return false;}
        if(!n||n>0x40000000){error="Invalid protection range.";return false;}MEMORY_WORKBENCH_REQUEST request{sizeof(request),MEMORY_WORKBENCH_VERSION,MW_PROTECT,Id.pid,Id.created,a,ULONG(n),p};MEMORY_WORKBENCH_REPLY reply{};
        if(io(request,{},reply,nullptr,error)&&reply.Status>=0){old=reply.Protection;return true;}if(error.isEmpty())error=QString("Ring0Core protection change failed: 0x%1").arg(quint32(reply.Status),8,16,QChar('0'));return false;
    }
    bool flush(Address a,quint64 n,QString &error) override {QMutexLocker lock(&Mutex);if(!valid()){error="Target exited.";return false;}if(FlushInstructionCache(Process,reinterpret_cast<void*>(a),n))return true;error=winError("Instruction cache flush failed");return false;}
    QJsonObject capabilities() const override {return {{"memoryBackend",Native?"Windows test adapter":"Ring0Core"},{"debugBackend","Windows debug events"},{"read",true},{"write",true},{"debug",true},{"vtObservation",false},{"vtReason","The installed VT bridge has no process-scoped observation adapter."},{"stopped",Debugger.stopped()}};}
    bool debug(const QString &c,const QJsonObject &a,QString &e) override {return Debugger.command(c,a,e);}
    QVector<DebugEvent> takeEvents() override {return Debugger.events();}
    QVector<Breakpoint> breakpoints() const override {return Debugger.breakpoints();}
    Context context() const override {return Debugger.context();}
private:
    bool valid()const{return Process&&Id.pid&&WaitForSingleObject(Process,0)==WAIT_TIMEOUT&&created(Process)==Id.created;}
    void close(){if(Process)CloseHandle(Process);Process=nullptr;if(Device!=INVALID_HANDLE_VALUE)CloseHandle(Device);Device=INVALID_HANDLE_VALUE;Id={};}
    bool io(const MEMORY_WORKBENCH_REQUEST &req,const QByteArray &payload,MEMORY_WORKBENCH_REPLY &reply,QByteArray *data,QString &error){
        QByteArray in(reinterpret_cast<const char*>(&req),sizeof(req));in.append(payload);QByteArray out(sizeof(reply)+(req.Operation==MW_READ?req.Length:0),0);DWORD returned=0;
        if(!DeviceIoControl(Device,IOCTL_MEMORY_WORKBENCH,in.data(),in.size(),out.data(),out.size(),&returned,nullptr)){error=winError("Ring0Core memory transfer failed; rebuild/load the workbench driver");return false;}
        if(returned<sizeof(reply)){error="Truncated Ring0Core memory reply.";return false;}memcpy(&reply,out.constData(),sizeof(reply));
        if(reply.Size!=sizeof(reply)||reply.Version!=MEMORY_WORKBENCH_VERSION||(reply.Status>=0&&reply.Created!=req.Created)||reply.Completed>req.Length||(req.Operation==MW_READ&&returned!=sizeof(reply)+reply.Completed)){error="Invalid Ring0Core memory reply.";return false;}
        if(data)*data=out.mid(sizeof(reply),reply.Completed);return true;
    }
    Transfer transfer(Address a,quint64 n,const QByteArray &payload,bool writing){
        QMutexLocker lock(&Mutex);Transfer result;if(!valid()||!n||n>64ull*1024*1024||a>~Address(0)-n){result.error="Invalid transfer or disconnected target.";return result;}
        for(quint64 offset=0;offset<n;){const auto take=ULONG(std::min<quint64>(MEMORY_WORKBENCH_MAX_TRANSFER,n-offset));
            if(Native){QByteArray b(take,0);SIZE_T done=0;const bool ok=writing?WriteProcessMemory(Process,reinterpret_cast<void*>(a+offset),payload.constData()+offset,take,&done)!=FALSE:ReadProcessMemory(Process,reinterpret_cast<void*>(a+offset),b.data(),take,&done)!=FALSE;result.completed+=done;if(!writing)result.bytes.append(b.constData(),done);if(!ok||done!=take){result.error=winError("Partial process memory transfer");break;}offset+=done;}
            else{MEMORY_WORKBENCH_REQUEST req{sizeof(req),MEMORY_WORKBENCH_VERSION,writing?MW_WRITE:MW_READ,Id.pid,Id.created,a+offset,take,0};MEMORY_WORKBENCH_REPLY reply{};QByteArray b;if(!io(req,writing?payload.mid(offset,take):QByteArray(),reply,&b,result.error))break;result.completed+=reply.Completed;if(!writing)result.bytes.append(b);if(reply.Status<0||reply.Completed!=take){result.error=QString("Partial Ring0Core transfer: %1 bytes, NTSTATUS 0x%2").arg(reply.Completed).arg(quint32(reply.Status),8,16,QChar('0'));break;}offset+=reply.Completed;}
        }return result;
    }
    bool Native=false;mutable QMutex Mutex;HANDLE Process=nullptr,Device=INVALID_HANDLE_VALUE;Target Id;quint64 Generation=0;ProcessDebugger Debugger;
};
std::mutex singletonMutex;std::shared_ptr<IMemoryWorkbenchService> singleton;
}
std::shared_ptr<IMemoryWorkbenchService> CreateMemoryWorkbenchService(){std::lock_guard lock(singletonMutex);if(!singleton)singleton=std::make_shared<MemoryService>(false);return singleton;}
std::shared_ptr<IMemoryWorkbenchService> CreateNativeWorkbenchTestService(){return std::make_shared<MemoryService>(true);}
void ShutdownMemoryWorkbenchService(){std::shared_ptr<IMemoryWorkbenchService> s;{std::lock_guard lock(singletonMutex);s=std::move(singleton);}if(s)s->detach();}
}
