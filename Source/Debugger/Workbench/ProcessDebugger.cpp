#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ProcessDebugger.h"
#undef slots
#include "../../../External/Zydis/Zydis.h"
#include <Windows.h>
#include <TlHelp32.h>
#include <QRegularExpression>
#include <QFile>
#include <deque>
#include <chrono>

namespace AegisNT::Workbench {
namespace {
QString failure(QString s){return s+QString(" (Windows error %1)").arg(GetLastError());}
struct ThreadContext {
    bool wow=false;CONTEXT native{};WOW64_CONTEXT x86{};
    explicit ThreadContext(bool w):wow(w){native.ContextFlags=CONTEXT_ALL;x86.ContextFlags=WOW64_CONTEXT_ALL;}
    bool get(HANDLE h){return wow?Wow64GetThreadContext(h,&x86)!=FALSE:GetThreadContext(h,&native)!=FALSE;}
    bool set(HANDLE h){return wow?Wow64SetThreadContext(h,&x86)!=FALSE:SetThreadContext(h,&native)!=FALSE;}
    quint64 ip()const{return wow?x86.Eip:native.Rip;}void ip(quint64 v){if(wow)x86.Eip=DWORD(v);else native.Rip=v;}
    quint64 sp()const{return wow?x86.Esp:native.Rsp;}
    void trap(bool yes){if(wow)x86.EFlags=yes?x86.EFlags|0x100:x86.EFlags&~0x100u;else native.EFlags=yes?native.EFlags|0x100:native.EFlags&~0x100u;}
    quint64 dr(int i)const{if(wow){switch(i){case 0:return x86.Dr0;case 1:return x86.Dr1;case 2:return x86.Dr2;case 3:return x86.Dr3;case 6:return x86.Dr6;default:return x86.Dr7;}}switch(i){case 0:return native.Dr0;case 1:return native.Dr1;case 2:return native.Dr2;case 3:return native.Dr3;case 6:return native.Dr6;default:return native.Dr7;}}
    void dr(int i,quint64 v){if(wow){switch(i){case 0:x86.Dr0=DWORD(v);break;case 1:x86.Dr1=DWORD(v);break;case 2:x86.Dr2=DWORD(v);break;case 3:x86.Dr3=DWORD(v);break;case 6:x86.Dr6=DWORD(v);break;default:x86.Dr7=DWORD(v);}}else{switch(i){case 0:native.Dr0=v;break;case 1:native.Dr1=v;break;case 2:native.Dr2=v;break;case 3:native.Dr3=v;break;case 6:native.Dr6=v;break;default:native.Dr7=v;}}}
    Context view(quint32 tid)const{Context c;c.thread=tid;
        if(wow){c.registers={{"eax",x86.Eax},{"ebx",x86.Ebx},{"ecx",x86.Ecx},{"edx",x86.Edx},{"esi",x86.Esi},{"edi",x86.Edi},{"esp",x86.Esp},{"ebp",x86.Ebp},{"eip",x86.Eip},{"eflags",x86.EFlags}};}
        else{c.registers={{"rax",native.Rax},{"rbx",native.Rbx},{"rcx",native.Rcx},{"rdx",native.Rdx},{"rsi",native.Rsi},{"rdi",native.Rdi},{"rsp",native.Rsp},{"rbp",native.Rbp},{"rip",native.Rip},{"r8",native.R8},{"r9",native.R9},{"r10",native.R10},{"r11",native.R11},{"r12",native.R12},{"r13",native.R13},{"r14",native.R14},{"r15",native.R15},{"eflags",native.EFlags}};}return c;}
    bool reg(QString n,quint64 v){n=n.toLower();if(n=="rip"||n=="eip"){ip(v);return true;}if(n=="eflags"){if(wow)x86.EFlags=DWORD(v);else native.EFlags=DWORD(v);return true;}
        if(wow){DWORD *p=n=="eax"?&x86.Eax:n=="ebx"?&x86.Ebx:n=="ecx"?&x86.Ecx:n=="edx"?&x86.Edx:n=="esi"?&x86.Esi:n=="edi"?&x86.Edi:n=="esp"?&x86.Esp:n=="ebp"?&x86.Ebp:nullptr;if(p){*p=DWORD(v);return true;}}
        else{DWORD64 *p=n=="rax"?&native.Rax:n=="rbx"?&native.Rbx:n=="rcx"?&native.Rcx:n=="rdx"?&native.Rdx:n=="rsi"?&native.Rsi:n=="rdi"?&native.Rdi:n=="rsp"?&native.Rsp:n=="rbp"?&native.Rbp:n=="r8"?&native.R8:n=="r9"?&native.R9:n=="r10"?&native.R10:n=="r11"?&native.R11:n=="r12"?&native.R12:n=="r13"?&native.R13:n=="r14"?&native.R14:n=="r15"?&native.R15:nullptr;if(p){*p=v;return true;}}return false;}
};
}
struct ProcessDebugger::Impl {
    IMemoryWorkbenchService &service;mutable std::mutex mutex;std::condition_variable wake;std::thread worker;
    struct Request{QString name;QJsonObject args;std::promise<QString> reply;};std::deque<std::shared_ptr<Request>> requests;
    std::atomic_bool closing{false};bool connected=false,stopped=false;DWORD pid=0,stopTid=0,stopPid=0,continueStatus=DBG_CONTINUE;
    QVector<Breakpoint> points;QMap<quint64,QByteArray> original;QMap<quint64,int> slots;QMap<quint64,bool> temporary;
    QMap<DWORD,QMap<int,QPair<quint64,quint64>>> savedDr;
    HANDLE eventProcess=nullptr;QMap<DWORD,HANDLE> eventThreads;
    QVector<DebugEvent> pending;Context current;quint64 next=1,sequence=0,rearm=0;DWORD rearmThread=0,stepThread=0;bool stopAfterStep=false;QVector<HANDLE> parked;
    explicit Impl(IMemoryWorkbenchService &s):service(s){}
    void trace(QString message){auto path=qEnvironmentVariable("AEGIS_WORKBENCH_TRACE");if(path.isEmpty())return;QFile file(path);if(file.open(QIODevice::WriteOnly|QIODevice::Append))file.write((message+'\n').toUtf8());}
    bool wow()const{return service.target().pointerSize==4;}
    bool byte(Address a,const QByteArray &b,QString &e){quint32 old; if(!service.protect(a,b.size(),PAGE_EXECUTE_READWRITE,old,e))return false;auto sent=service.write(a,b);quint32 discard;QString restore;service.protect(a,b.size(),old,discard,restore);QString flush;service.flush(a,b.size(),flush);if(!sent.ok()||service.read(a,b.size()).bytes!=b){e=sent.error.isEmpty()?"Breakpoint byte verification failed.":sent.error;return false;}if(!restore.isEmpty()||!flush.isEmpty()){e=restore+flush;return false;}return true;}
    void publish(QString reason,quint64 bp,DWORD tid,const ThreadContext *ctx=nullptr){std::lock_guard lock(mutex);DebugEvent e;e.sequence=++sequence;e.breakpoint=bp;e.thread=tid;e.reason=reason;if(ctx){e.context=ctx->view(tid);e.instruction=ctx->ip();current=e.context;}if(pending.size()>=4096){pending.remove(0,1024);e.reason+="; 1024 older events dropped";}pending.append(e);}
    void releaseParked(){for(auto h:parked){ResumeThread(h);CloseHandle(h);}parked.clear();}
    bool eachThread(const std::function<bool(HANDLE,DWORD,ThreadContext&,QString&)> &fn,QString &e){auto snap=CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD,0);if(snap==INVALID_HANDLE_VALUE){e=failure("Thread enumeration failed");return false;}THREADENTRY32 t{sizeof(t)};bool ok=true;
        if(Thread32First(snap,&t))do{if(t.th32OwnerProcessID!=pid)continue;auto h=OpenThread(THREAD_GET_CONTEXT|THREAD_SET_CONTEXT|THREAD_SUSPEND_RESUME,FALSE,t.th32ThreadID);if(!h){e=failure("OpenThread failed");ok=false;break;}bool suspended=!stopped;if(suspended&&SuspendThread(h)==DWORD(-1)){CloseHandle(h);e=failure("SuspendThread failed");ok=false;break;}ThreadContext ctx(wow());if(!ctx.get(h)||!fn(h,t.th32ThreadID,ctx,e)){if(e.isEmpty())e=failure("Thread context update failed");ok=false;}if(suspended)ResumeThread(h);CloseHandle(h);if(!ok)break;}while(Thread32Next(snap,&t));CloseHandle(snap);return ok;}
    bool installHardware(Breakpoint &bp,QString &e){
        int slot=-1;quint64 used=0;for(auto s:slots)used|=quint64(1)<<s;
        bool ok=eachThread([&](HANDLE,DWORD,ThreadContext &c,QString&){for(int i=0;i<4;++i)if(c.dr(7)&(3ull<<(i*2)))used|=1ull<<i;return true;},e);if(!ok)return false;
        for(int i=0;i<4;++i)if(!(used&(1ull<<i))){slot=i;break;}if(slot<0){e="All four hardware breakpoint slots are occupied.";return false;}
        slots[bp.id]=slot;
        ok=eachThread([&](HANDLE h,DWORD tid,ThreadContext &c,QString&){savedDr[tid][slot]={c.dr(slot),(c.dr(7)>>(slot*2))&3ull|(((c.dr(7)>>(16+slot*4))&15ull)<<2)};auto dr7=c.dr(7);c.dr(slot,bp.address);int len=bp.length==8?2:bp.length==4?3:bp.length==2?1:0;const auto rw=bp.kind==1?0:bp.kind==2?1:3;c.dr(7,(dr7&~((3ull<<(slot*2))|(15ull<<(16+slot*4))))|(1ull<<(slot*2))|(quint64(rw|(len<<2))<<(16+slot*4)));return c.set(h);},e);
        if(!ok){restoreHardware(bp.id);slots.remove(bp.id);}return ok;
    }
    void restoreHardware(quint64 id){if(!slots.contains(id))return;const int s=slots[id];QString e;eachThread([&](HANDLE h,DWORD tid,ThreadContext &c,QString&){if(!savedDr.contains(tid)||!savedDr[tid].contains(s))return true;auto saved=savedDr[tid].take(s);const quint64 mask=(3ull<<(s*2))|(15ull<<(16+s*4));c.dr(s,saved.first);c.dr(7,(c.dr(7)&~mask)|((saved.second&3)<<(s*2))|((saved.second>>2)<<(16+s*4)));c.dr(6,c.dr(6)&~(1ull<<s));return c.set(h);},e);slots.remove(id);}
    bool condition(const Breakpoint &b,const ThreadContext &c,QString &e){if(b.condition.trimmed().isEmpty())return true;auto m=QRegularExpression("^\\s*@?([a-zA-Z0-9]+)\\s*(==|!=|>=|<=|>|<)\\s*(0x[0-9a-fA-F]+|[0-9]+)\\s*$").match(b.condition);if(!m.hasMatch()){e="Unsupported condition; use register ==/!=/>/</>=/<= integer.";return true;}const auto regs=c.view(0).registers;auto it=regs.find(m.captured(1).toLower());if(it==regs.end()){e="Unknown register in breakpoint condition.";return true;}bool ok;const auto v=m.captured(3).toULongLong(&ok,0);auto a=it.value();auto op=m.captured(2);return op=="=="?a==v:op=="!="?a!=v:op==">"?a>v:op=="<"?a<v:op==">="?a>=v:a<=v;}
    bool add(const QJsonObject &a,QString &e){Breakpoint b;b.id=next++;b.address=a["address"].toString().toULongLong(nullptr,16);b.kind=a["kind"].toInt();b.length=a["length"].toInt(1);b.logOnly=a["logOnly"].toBool();b.condition=a["condition"].toString();
        if(!b.address||b.kind<0||b.kind>3||!(b.length==1||b.length==2||b.length==4||b.length==8)||(b.kind<=1&&b.length!=1)||(b.kind>1&&b.address%b.length)||(wow()&&b.length==8)){e="Invalid breakpoint address, type, alignment or length.";return false;}
        for(auto &p:points)if(p.address==b.address&&p.kind==b.kind){e="A breakpoint already exists at this address.";return false;}
        if(b.kind==0){auto data=service.read(b.address,1);if(data.bytes.size()!=1){e="Cannot read breakpoint instruction.";return false;}if(data.bytes[0]==char(0xcc)){e="The instruction already contains INT3.";return false;}if(!byte(b.address,QByteArray(1,char(0xcc)),e)){QString ignored;byte(b.address,data.bytes,ignored);return false;}original[b.id]=data.bytes;}
        else if(!installHardware(b,e))return false;
        if(a["temporary"].toBool())temporary[b.id]=true;{std::lock_guard lock(mutex);points.append(b);}return true;
    }
    bool remove(quint64 id,QString &e){auto it=std::find_if(points.begin(),points.end(),[&](auto b){return b.id==id;});if(it==points.end()){e="Breakpoint was not found.";return false;}if(it->kind==0){if(service.read(it->address,1).bytes==QByteArray(1,char(0xcc))&&!byte(it->address,original[id],e))return false;original.remove(id);if(rearm==id)rearm=0;}else restoreHardware(id);temporary.remove(id);{std::lock_guard lock(mutex);points.erase(it);}return true;}
    bool resume(bool step,QString &e){if(!stopped){e="Target is not stopped.";return false;}auto h=OpenThread(THREAD_GET_CONTEXT|THREAD_SET_CONTEXT,FALSE,stopTid);if(!h){e=failure("OpenThread failed");return false;}ThreadContext c(wow());bool ok=c.get(h);if(ok){c.trap(step||rearm);if(rearm){ // Keep other threads from passing the temporarily restored instruction.
                QString ignored;eachThread([&](HANDLE th,DWORD tid,ThreadContext&,QString&){if(tid!=stopTid){HANDLE own=OpenThread(THREAD_SUSPEND_RESUME,FALSE,tid);if(own&&SuspendThread(own)!=DWORD(-1))parked.append(own);else if(own)CloseHandle(own);}return true;},ignored);
            }ok=c.set(h);}CloseHandle(h);if(!ok){e=failure("Cannot set single-step context");releaseParked();return false;}stopAfterStep=step;stepThread=step?stopTid:0;if(rearm)rearmThread=stopTid;if(!ContinueDebugEvent(stopPid,stopTid,continueStatus)){e=failure("ContinueDebugEvent failed");releaseParked();return false;}{std::lock_guard lock(mutex);stopped=false;}return true;}
    QString execute(const QString &name,const QJsonObject &a){QString e;trace(QString("COMMAND %1 stopped=%2 rearm=%3 stepThread=%4").arg(name).arg(stopped).arg(rearm).arg(stepThread));
        if(name=="attach"){if(connected)return {};pid=service.target().pid;if(!pid||!DebugActiveProcess(pid))return failure("DebugActiveProcess failed");DebugSetProcessKillOnExit(FALSE);connected=true;return {};}
        if(!connected)return "Attach the process debugger first.";
        if(name=="pause"){auto h=OpenProcess(PROCESS_ALL_ACCESS,FALSE,pid);if(!h)return failure("Cannot open process to interrupt");bool ok=DebugBreakProcess(h)!=FALSE;CloseHandle(h);return ok?QString():failure("DebugBreakProcess failed");}
        if(name=="breakpoint"){add(a,e);return e;}if(name=="removeBreakpoint"){remove(a["id"].toString().toULongLong(),e);return e;}
        if(name=="continue"||name=="stepInto"){resume(name=="stepInto",e);return e;}
        if(name=="runTo"||name=="stepOver"||name=="stepOut"){
            if(!stopped)return "Pause the target before stepping.";auto h=OpenThread(THREAD_GET_CONTEXT,FALSE,stopTid);ThreadContext c(wow());if(!h||!c.get(h)){if(h)CloseHandle(h);return failure("Cannot read thread context");}CloseHandle(h);Address nextAddress=0;
            if(name=="runTo")nextAddress=a["address"].toString().toULongLong(nullptr,16);
            else if(name=="stepOut"){auto b=service.read(c.sp(),wow()?4:8).bytes;if(b.size()!=(wow()?4:8))return "Stack return address is unreadable.";memcpy(&nextAddress,b.constData(),b.size());}
            else{auto b=service.read(c.ip(),15).bytes;ZydisDecoder d;ZydisDecoderInit(&d,wow()?ZYDIS_MACHINE_MODE_LEGACY_32:ZYDIS_MACHINE_MODE_LONG_64,wow()?ZYDIS_STACK_WIDTH_32:ZYDIS_STACK_WIDTH_64);ZydisDecodedInstruction ins{};if(!ZYAN_SUCCESS(ZydisDecoderDecodeInstruction(&d,nullptr,b.constData(),b.size(),&ins)))return "Cannot decode the current instruction.";if(ins.meta.category!=ZYDIS_CATEGORY_CALL){resume(true,e);return e;}nextAddress=c.ip()+ins.length;}
            if(add({{"address",QString::number(nextAddress,16)},{"temporary",true}},e))resume(false,e);return e;
        }
        if(name=="writeRegister"){if(!stopped)return "Pause the target before editing registers.";auto h=OpenThread(THREAD_GET_CONTEXT|THREAD_SET_CONTEXT,FALSE,stopTid);ThreadContext c(wow());bool ok=h&&c.get(h)&&c.reg(a["name"].toString(),a["value"].toString().toULongLong(nullptr,16))&&c.set(h);if(h)CloseHandle(h);if(!ok)return failure("Register edit failed");{std::lock_guard lock(mutex);current=c.view(stopTid);}return {};}
        if(name=="detach"){cleanup();return {};}
        return "Unknown process debugger command: "+name;
    }
    void cleanup(){if(connected){QString e;auto copy=points;for(auto &p:copy)remove(p.id,e);if(stepThread||rearmThread)eachThread([&](HANDLE h,DWORD tid,ThreadContext &c,QString&){if(tid!=stepThread&&tid!=rearmThread)return true;c.trap(false);return c.set(h);},e);releaseParked();if(stopped)ContinueDebugEvent(stopPid,stopTid,continueStatus);DebugActiveProcessStop(pid);}connected=false;eventThreads.clear();eventProcess=nullptr;{std::lock_guard lock(mutex);stopped=false;points.clear();current={};}original.clear();temporary.clear();slots.clear();savedDr.clear();pid=0;rearm=0;stepThread=rearmThread=0;}
    void event(DEBUG_EVENT &event){DWORD disposition=DBG_CONTINUE;bool hold=false;trace(QString("EVENT %1 tid=%2 exception=%3 first=%4 rearm=%5").arg(event.dwDebugEventCode).arg(event.dwThreadId).arg(event.dwDebugEventCode==EXCEPTION_DEBUG_EVENT?event.u.Exception.ExceptionRecord.ExceptionCode:0,8,16,QChar('0')).arg(event.dwDebugEventCode==EXCEPTION_DEBUG_EVENT?event.u.Exception.dwFirstChance:0).arg(rearm));
        // 调试事件进程/线程句柄属于调试对象。 Windows
        // 在持续退出事件时关闭它们；于创建风险控制点收盘
        //复用前即自动关闭。这里只有 hFile 是调用者拥有的。
        if(event.dwDebugEventCode==CREATE_PROCESS_DEBUG_EVENT){if(event.u.CreateProcessInfo.hFile)CloseHandle(event.u.CreateProcessInfo.hFile);eventProcess=event.u.CreateProcessInfo.hProcess;eventThreads[event.dwThreadId]=event.u.CreateProcessInfo.hThread;}
        else if(event.dwDebugEventCode==CREATE_THREAD_DEBUG_EVENT){ // 在附加后创建的线程上编程活动比较器。
            auto h=event.u.CreateThread.hThread;eventThreads[event.dwThreadId]=h;ThreadContext c(wow());if(c.get(h)){for(auto &bp:points)if(bp.kind&&slots.contains(bp.id)){int s=slots[bp.id];if(c.dr(7)&(3ull<<(s*2))){publish("New-thread hardware slot conflict",bp.id,event.dwThreadId);continue;}savedDr[event.dwThreadId][s]={c.dr(s),0};c.dr(s,bp.address);int len=bp.length==8?2:bp.length==4?3:bp.length==2?1:0;int rw=bp.kind==1?0:bp.kind==2?1:3;c.dr(7,c.dr(7)|(1ull<<(s*2))|(quint64(rw|(len<<2))<<(16+s*4)));}c.set(h);}
        }else if(event.dwDebugEventCode==EXIT_THREAD_DEBUG_EVENT){eventThreads.remove(event.dwThreadId);savedDr.remove(event.dwThreadId);
        }else if(event.dwDebugEventCode==LOAD_DLL_DEBUG_EVENT){if(event.u.LoadDll.hFile)CloseHandle(event.u.LoadDll.hFile);}
        else if(event.dwDebugEventCode==EXCEPTION_DEBUG_EVENT){
            auto h=OpenThread(THREAD_GET_CONTEXT|THREAD_SET_CONTEXT,FALSE,event.dwThreadId);ThreadContext c(wow());if(!h||!c.get(h)){if(h)CloseHandle(h);disposition=DBG_EXCEPTION_NOT_HANDLED;}
            else{trace(QString("CONTEXT rip=%1 rsp=%2 flags=%3").arg(c.ip(),0,16).arg(c.sp(),0,16).arg(c.view(0).registers["eflags"],0,16));auto code=event.u.Exception.ExceptionRecord.ExceptionCode;quint64 hit=0;QString reason;
                if(code==EXCEPTION_BREAKPOINT||code==0x4000001f){Address address=quint64(event.u.Exception.ExceptionRecord.ExceptionAddress);for(auto &bp:points)if(bp.kind==0&&bp.address==address){hit=bp.id;break;}
                    if(hit){c.ip(address);QString e;if(byte(address,original[hit],e)){rearm=hit;rearmThread=event.dwThreadId;c.set(h);}else reason=e;}else reason="Process breakpoint";
                }else if(code==EXCEPTION_SINGLE_STEP||code==0x4000001e){
                    if(rearm&&rearmThread==event.dwThreadId){const auto id=rearm;rearm=0;for(auto &bp:points)if(bp.id==id){QString e;if(!byte(bp.address,QByteArray(1,char(0xcc)),e))reason=e;}releaseParked();rearmThread=0;if(stopAfterStep){reason="Single step";stepThread=0;}else if(reason.isEmpty()){c.trap(false);c.set(h);CloseHandle(h);ContinueDebugEvent(event.dwProcessId,event.dwThreadId,DBG_CONTINUE);return;}}
                    else {for(auto &bp:points)if(bp.kind&&slots.contains(bp.id)&&savedDr.value(event.dwThreadId).contains(slots[bp.id])&&(c.dr(6)&(1ull<<slots[bp.id]))){hit=bp.id;c.dr(6,c.dr(6)&~(1ull<<slots[bp.id]));if(bp.kind==1){if(c.wow)c.x86.EFlags|=0x10000;else c.native.EFlags|=0x10000;}break;}if(hit)reason="Hardware breakpoint";else if(stepThread==event.dwThreadId){reason="Single step";stepThread=0;}else disposition=DBG_EXCEPTION_NOT_HANDLED;if(hit||!reason.isEmpty()){c.trap(false);c.set(h);}}
                }else{disposition=DBG_EXCEPTION_NOT_HANDLED;if(!event.u.Exception.dwFirstChance)reason=QString("Unhandled exception 0x%1").arg(code,8,16,QChar('0'));}
                if(hit){auto it=std::find_if(points.begin(),points.end(),[&](auto p){return p.id==hit;});if(it!=points.end()){QString conditionError;const bool accepted=condition(*it,c,conditionError);{std::lock_guard lock(mutex);++it->hits;}hold=accepted&&!it->logOnly;if(accepted)publish(conditionError.isEmpty()?(it->kind==0?"Software breakpoint":"Hardware breakpoint"):conditionError,hit,event.dwThreadId,&c);if(temporary.contains(hit)){QString e;remove(hit,e);rearm=0;hold=true;}}}
                else if(!reason.isEmpty()){publish(reason,0,event.dwThreadId,&c);hold=true;}
                if(hit&&!hold&&rearm){QString ignored;eachThread([&](HANDLE,DWORD tid,ThreadContext&,QString&){if(tid!=event.dwThreadId){auto own=OpenThread(THREAD_SUSPEND_RESUME,FALSE,tid);if(own&&SuspendThread(own)!=DWORD(-1))parked.append(own);else if(own)CloseHandle(own);}return true;},ignored);c.trap(true);stopAfterStep=false;c.set(h);}
                if(hold){c.trap(false);c.set(h);std::lock_guard lock(mutex);stopped=true;current=c.view(event.dwThreadId);stopTid=event.dwThreadId;stopPid=event.dwProcessId;continueStatus=disposition;}
                CloseHandle(h);
            }
        }else if(event.dwDebugEventCode==EXIT_PROCESS_DEBUG_EVENT){publish("Process exited",0,event.dwThreadId);connected=false;eventProcess=nullptr;eventThreads.clear();{std::lock_guard lock(mutex);stopped=false;points.clear();current={};}releaseParked();}
        if(!hold)ContinueDebugEvent(event.dwProcessId,event.dwThreadId,disposition);
    }
    void loop(){while(!closing){std::shared_ptr<Request> request;{std::unique_lock lock(mutex);if(requests.empty()&&(!connected||stopped))wake.wait_for(lock,std::chrono::milliseconds(20));if(!requests.empty()){request=requests.front();requests.pop_front();}}
            if(request){try{request->reply.set_value(execute(request->name,request->args));}catch(...){request->reply.set_value("Process debugger operation failed.");}}
            if(connected&&!stopped){DEBUG_EVENT ev{};if(WaitForDebugEvent(&ev,20))event(ev);}
        }cleanup();std::lock_guard lock(mutex);for(auto &r:requests)r->reply.set_value("Debugger is shutting down.");requests.clear();}
};
ProcessDebugger::ProcessDebugger(IMemoryWorkbenchService &s):P(std::make_unique<Impl>(s)){}
ProcessDebugger::~ProcessDebugger(){shutdown();}
bool ProcessDebugger::command(const QString &name,const QJsonObject &args,QString &error){if(!P->worker.joinable()){P->closing=false;P->worker=std::thread([this]{P->loop();});}auto r=std::make_shared<Impl::Request>();r->name=name;r->args=args;auto result=r->reply.get_future();{std::lock_guard lock(P->mutex);P->requests.push_back(r);}P->wake.notify_all();error=result.get();return error.isEmpty();}
void ProcessDebugger::shutdown(){P->closing=true;P->wake.notify_all();if(P->worker.joinable())P->worker.join();}
QVector<DebugEvent> ProcessDebugger::events(){std::lock_guard lock(P->mutex);auto out=std::move(P->pending);P->pending.clear();return out;}
QVector<Breakpoint> ProcessDebugger::breakpoints()const{std::lock_guard lock(P->mutex);return P->points;}
Context ProcessDebugger::context()const{std::lock_guard lock(P->mutex);return P->current;}
bool ProcessDebugger::stopped()const{std::lock_guard lock(P->mutex);return P->stopped;}
}
