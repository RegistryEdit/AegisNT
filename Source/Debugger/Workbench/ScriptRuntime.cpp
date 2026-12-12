#include "Workbench.h"
#undef emit
#include <asmjit/x86.h>
#include <asmtk/asmtk.h>
extern "C" {
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
}
#include <QElapsedTimer>
#include <QRegularExpression>
#include <QUuid>
#include <algorithm>
#include <cstring>
#include <mutex>
#include <thread>
#include <chrono>
#include <cmath>

namespace AegisNT::Workbench {
namespace {
QVector<Address> aob(Workspace &w,QString pattern,QString module,std::atomic_bool &cancel,QString &error){
    QByteArray query,mask;if(!ParsePattern(pattern,query,mask,error))return {};Address lo=0,hi=~Address(0);
    if(!module.isEmpty()){auto mods=w.service->modules(error);auto m=std::find_if(mods.cbegin(),mods.cend(),[&](auto &x){return x.name.compare(module,Qt::CaseInsensitive)==0;});if(m==mods.cend()){error="Unknown AOB module: "+module;return {};}lo=m->base;hi=m->base+m->size;}
    QVector<Address> out;auto regions=w.service->regions(error);if(!error.isEmpty())return out;
    for(auto &r:regions)if(r.readable){Address begin=std::max(lo,r.base),end=std::min(hi,r.base+r.size);QByteArray tail;for(auto a=begin;a<end&&!cancel;){auto take=std::min<quint64>(1<<20,end-a);auto got=w.service->read(a,take);const auto bytes=tail+got.bytes;const auto base=a-tail.size();
        for(int i=0;i+query.size()<=bytes.size();++i){if((i&4095)==0&&cancel)break;bool match=true;for(int j=0;j<query.size();++j)if((bytes[i+j]&mask[j])!=(query[j]&mask[j])){match=false;break;}if(match)out.append(base+quint64(i));}
        tail=got.bytes.size()==take?bytes.right(std::min(int(query.size())-1,int(bytes.size()))):QByteArray();a+=take;
    }}if(cancel)error="Script cancelled.";return out;
}
QString trimComment(QString line){bool quote=false;for(int i=0;i<line.size();++i){if(line[i]=='\'')quote=!quote;if(!quote&&(line[i]==';'||(line[i]=='/'&&i+1<line.size()&&line[i+1]=='/')))return line.left(i).trimmed();}return line.trimmed();}
QStringList args(const QString &line){QStringList out;QString part;int depth=0;bool quote=false;for(auto c:line){if(c=='\'')quote=!quote;if(!quote){if(c=='('||c=='[')++depth;if(c==')'||c==']')--depth;if(c==','&&depth==0){out.append(part.trimmed());part.clear();continue;}}part+=c;}out.append(part.trimmed());return out;}
QString ceNumbers(QString s){ // CE 将裸数字汇编文字视为十六进制。
    s.replace(QRegularExpression("\\(float\\)([-+0-9.eE]+)"),"__FLOAT_\\1");
    auto matches=QRegularExpression("(?<![A-Za-z0-9_])(#?[0-9][0-9A-Fa-f]*)(?![A-Za-z0-9_])").globalMatch(s);QVector<QRegularExpressionMatch> list;while(matches.hasNext())list.append(matches.next());for(auto i=list.crbegin();i!=list.crend();++i){auto v=i->captured();s.replace(i->capturedStart(),i->capturedLength(),v.startsWith('#')?v.mid(1):"0x"+v);}return s;
}
}
struct ScriptRuntime::Impl {
    Workspace &w;lua_State *L=nullptr;std::atomic_bool cancelled{false};QString output;std::recursive_mutex mutex;int nesting=0;
    struct Enabled{QVector<Patch> patches;QMap<QString,Address> allocations;QStringList symbols;QString source;Target target;bool disabled=false;QMap<QString,Address> priorSymbols;QMap<QString,QString> definitions;};QMap<QString,Enabled> enabled;
    struct Timer{int callback=LUA_NOREF;quint64 interval=1000,next=0;bool enabled=true;};QMap<int,Timer> timers;int timerId=0;QElapsedTimer clock;
    struct MemScan{std::unique_ptr<ScanSession> scan;ValueSpec spec;QString error;};QMap<int,std::shared_ptr<MemScan>> scans;int scanId=0;
    struct LuaThread{lua_State *state=nullptr;int reference=LUA_NOREF;int arguments=0;quint64 next=0;};QMap<int,LuaThread> threads;int threadId=0;
    explicit Impl(Workspace &workspace):w(workspace){clock.start();}
    static Impl *self(lua_State *l){return static_cast<Impl*>(lua_touserdata(l,lua_upvalueindex(1)));}
    static QString str(lua_State *l,int i){size_t n=0;auto p=luaL_checklstring(l,i,&n);return QString::fromUtf8(p,int(n));}
    static void push(lua_State *l,const QString &s){auto b=s.toUtf8();lua_pushlstring(l,b.constData(),b.size());}
    Address address(lua_State *l,int i){if(lua_isinteger(l,i))return Address(lua_tointeger(l,i));QString e;auto a=w.resolve(str(l,i),e);if(!e.isEmpty())throw e;return a;}
    static int error(lua_State *l,const QString &e){auto b=e.toUtf8();lua_pushlstring(l,b.constData(),b.size());return lua_error(l);}
    static void hook(lua_State *l,lua_Debug*){auto p=*static_cast<Impl**>(lua_getextraspace(l));if(p->cancelled)luaL_error(l,"Script cancelled.");}
    static int bridge(lua_State *l){auto p=self(l);int op=int(lua_tointeger(l,lua_upvalueindex(2)));if(lua_istable(l,lua_upvalueindex(3))&&(!lua_istable(l,1)||!lua_rawequal(l,1,lua_upvalueindex(3)))){lua_pushvalue(l,lua_upvalueindex(3));lua_insert(l,1);}try{return p->call(l,op);}catch(const QString &e){return error(l,e);}catch(...){return luaL_error(l,"Workbench API operation failed.");}}
    void bind(const char *name,int op){lua_pushlightuserdata(L,this);lua_pushinteger(L,op);lua_pushcclosure(L,bridge,2);lua_setglobal(L,name);}
    void closure(lua_State *l,int op){lua_pushlightuserdata(l,this);lua_pushinteger(l,op);lua_pushcclosure(l,bridge,2);}
    void bound(lua_State *l,int op,int object){object=lua_absindex(l,object);lua_pushlightuserdata(l,this);lua_pushinteger(l,op);lua_pushvalue(l,object);lua_pushcclosure(l,bridge,3);}
    void init(){if(L)return;L=luaL_newstate();*static_cast<Impl**>(lua_getextraspace(L))=this;luaL_openlibs(L);lua_sethook(L,hook,LUA_MASKCOUNT,10000);
        const char *names[]={"print","getCEVersion","getAddress","getAddressSafe","getOpenedProcessID","openProcess","readBytes","writeBytes","readInteger","writeInteger","readQword","writeQword","readFloat","writeFloat","readDouble","writeDouble","readString","writeString","registerSymbol","unregisterSymbol","AOBScan","autoAssemble","getAddressList","createTimer","sleep","createMemScan","createFoundList"};for(int i=0;i<int(std::size(names));++i)bind(names[i],i);
        bind("readSmallInteger",28);bind("writeSmallInteger",29);
        bind("createThread",30);
        const char *modes[]={"soExactValue","soValueBetween","soBiggerThan","soSmallerThan","soUnknownValue","soChanged","soUnchanged","soIncreasedValue","soDecreasedValue","soIncreasedValueBy","soDecreasedValueBy"};for(int i=0;i<int(std::size(modes));++i){lua_pushinteger(L,i);lua_setglobal(L,modes[i]);}lua_pushinteger(L,0);lua_setglobal(L,"rtRounded");lua_pushinteger(L,0);lua_setglobal(L,"fsmNotAligned");lua_pushinteger(L,1);lua_setglobal(L,"fsmAligned");
        const char *types[]={"vtByte","vtWord","vtDword","vtQword","vtSingle","vtDouble","vtString","vtUnicodeString","vtByteArray"};for(int i=0;i<9;++i){lua_pushinteger(L,i);lua_setglobal(L,types[i]);}
        const char *compat="syntaxcheck=false\nfunction getMainForm() return nil end\nfunction synchronize(f) return f() end\n";
        luaL_dostring(L,compat);
    }
    void recordObject(lua_State *l,const QString &id){lua_newtable(l);push(l,id);lua_setfield(l,-2,"__record");lua_newtable(l);closure(l,40);lua_setfield(l,-2,"__index");closure(l,41);lua_setfield(l,-2,"__newindex");lua_setmetatable(l,-2);}
    AddressRecord &record(lua_State *l){lua_getfield(l,1,"__record");auto id=str(l,-1);lua_pop(l,1);for(auto &r:w.records)if(r.id==id)return r;throw QString("Address record no longer exists.");}
    int call(lua_State *l,int op){
        if(cancelled)throw QString("Script cancelled.");
        if(op==0){QStringList list;for(int i=1;i<=lua_gettop(l);++i){size_t n;const char *s=luaL_tolstring(l,i,&n);list.append(QString::fromUtf8(s,int(n)));lua_pop(l,1);}output+=list.join('\t')+'\n';return 0;}
        if(op==1){lua_pushnumber(l,7.5);return 1;}
        if(op==2||op==3){QString e;Address a;if(lua_isinteger(l,1))a=Address(lua_tointeger(l,1));else a=w.resolve(str(l,1),e);if(!e.isEmpty()){if(op==3){lua_pushnil(l);return 1;}throw e;}lua_pushinteger(l,lua_Integer(a));return 1;}
        if(op==4){lua_pushinteger(l,w.service->target().pid);return 1;}
        if(op==5){quint32 pid=lua_isinteger(l,1)?quint32(lua_tointeger(l,1)):0;QString e;if(!pid){auto name=str(l,1);for(auto v:w.service->processes(e)){auto o=v.toObject();if(o["name"].toString().compare(name,Qt::CaseInsensitive)==0){pid=o["pid"].toInt();break;}}}if(!pid)throw QString("Process was not found.");if(pid!=w.service->target().pid)throw QString("Select this process in the workbench before running its table.");lua_pushboolean(l,1);return 1;}
        if(op==6){auto a=address(l,1);int n=int(luaL_optinteger(l,2,1));if(n<1||n>1048576)throw QString("readBytes length is outside 1..1048576.");auto b=w.service->read(a,n);if(b.bytes.size()!=n)throw b.error;if(lua_toboolean(l,3)){lua_newtable(l);for(int i=0;i<n;++i){lua_pushinteger(l,quint8(b.bytes[i]));lua_rawseti(l,-2,i+1);}return 1;}if(n>4096||!lua_checkstack(l,n))throw QString("Use readBytes(address,length,true) for more than 4096 results.");for(auto c:b.bytes)lua_pushinteger(l,quint8(c));return n;}
        if(op==7){auto a=address(l,1);QByteArray b;if(lua_istable(l,2)){for(int i=1;i<=lua_rawlen(l,2);++i){lua_rawgeti(l,2,i);b.append(char(luaL_checkinteger(l,-1)));lua_pop(l,1);}}else for(int i=2;i<=lua_gettop(l);++i)b.append(char(luaL_checkinteger(l,i)));QString e;if(!w.patch(a,b,e))throw e;lua_pushinteger(l,b.size());return 1;}
        if((op>=8&&op<=15)||op==28||op==29){bool write=(op%2)==1;ValueType t=op<=9?ValueType::U32:op<=11?ValueType::U64:op<=13?ValueType::Float:op<=15?ValueType::Double:ValueType::U16;ValueSpec s;s.type=t;auto a=address(l,1);
            if(write){QString e;auto text=std::isfinite(lua_tonumber(l,2))&&int(t)>=4?QString::number(luaL_checknumber(l,2),'g',17):QString::number(qint64(luaL_checkinteger(l,2)));s.signedValue=text.startsWith('-');auto b=Encode(text,s,e);if(!e.isEmpty()||!w.patch(a,b,e))throw e;lua_pushboolean(l,1);}
            else{auto got=w.service->read(a,Width(s));if(got.bytes.size()!=Width(s))throw got.error;if(t==ValueType::Float){float v;memcpy(&v,got.bytes.constData(),4);lua_pushnumber(l,v);}else if(t==ValueType::Double){double v;memcpy(&v,got.bytes.constData(),8);lua_pushnumber(l,v);}else{quint64 v=0;memcpy(&v,got.bytes.constData(),got.bytes.size());lua_pushinteger(l,lua_Integer(v));}}return 1;
        }
        if(op==16){auto a=address(l,1);int n=std::clamp(int(luaL_optinteger(l,2,50)),1,65536);bool unicode=lua_toboolean(l,3);auto b=w.service->read(a,n*(unicode?2:1)).bytes;ValueSpec s;s.type=unicode?ValueType::Unicode:ValueType::String;s.length=unicode?b.size()/2:b.size();auto text=Decode(b,s);auto nul=text.indexOf(QChar(0));if(nul>=0)text.truncate(nul);push(l,text);return 1;}
        if(op==17){auto a=address(l,1);ValueSpec s;s.type=lua_toboolean(l,3)?ValueType::Unicode:ValueType::String;QString e;auto b=Encode(str(l,2),s,e);if(!w.patch(a,b,e))throw e;lua_pushboolean(l,1);return 1;}
        if(op==18){auto n=str(l,1);w.symbols[n]=address(l,2);return 0;}if(op==19){w.symbols.remove(str(l,1));return 0;}
        if(op==20){QString e;auto hits=aob(w,str(l,1),{},cancelled,e);if(!e.isEmpty())throw e;if(hits.isEmpty()){lua_pushnil(l);return 1;}lua_newtable(l);lua_pushinteger(l,hits.size());lua_setfield(l,-2,"Count");for(int i=0;i<hits.size();++i){push(l,QString::number(hits[i],16));lua_rawseti(l,-2,i);}bound(l,50,-1);lua_setfield(l,-2,"destroy");return 1;}
        if(op==21){QString e;const bool disable=lua_istable(l,2);auto source=str(l,1);const QString id="lua:"+QString::number(qHash(source));bool ok=assemble(source,!disable,id,e);lua_pushboolean(l,ok);if(!ok){push(l,e);return 2;}lua_newtable(l);push(l,id);lua_setfield(l,-2,"id");return 2;}
        if(op==22){lua_newtable(l);lua_pushinteger(l,w.records.size());lua_setfield(l,-2,"Count");bound(l,42,-1);lua_setfield(l,-2,"getMemoryRecord");bound(l,43,-1);lua_setfield(l,-2,"getMemoryRecordByDescription");bound(l,44,-1);lua_setfield(l,-2,"createMemoryRecord");lua_newtable(l);closure(l,45);lua_setfield(l,-2,"__index");lua_setmetatable(l,-2);return 1;}
        if(op==23){int id=++timerId;timers[id]={LUA_NOREF,1000,quint64(clock.elapsed()+1000),lua_gettop(l)<2||lua_toboolean(l,2)};lua_newtable(l);lua_pushinteger(l,id);lua_setfield(l,-2,"__timer");lua_newtable(l);closure(l,46);lua_setfield(l,-2,"__newindex");closure(l,47);lua_setfield(l,-2,"__index");lua_setmetatable(l,-2);return 1;}
        if(op==24){const auto ms=std::clamp(luaL_checkinteger(l,1),lua_Integer(0),lua_Integer(60000));if(lua_isyieldable(l)){lua_pushinteger(l,ms);return lua_yield(l,1);}QElapsedTimer t;t.start();while(t.elapsed()<ms){if(cancelled)throw QString("Script cancelled.");std::this_thread::sleep_for(std::chrono::milliseconds(5));}return 0;}
        if(op==30){luaL_checktype(l,1,LUA_TFUNCTION);const int count=lua_gettop(l);if(threads.size()>=128)throw QString("Maximum 128 Lua background tasks.");const int id=++threadId;auto co=lua_newthread(l);int reference=luaL_ref(l,LUA_REGISTRYINDEX);*static_cast<Impl**>(lua_getextraspace(co))=this;lua_sethook(co,hook,LUA_MASKCOUNT,10000);lua_pushvalue(l,1);lua_xmove(l,co,1);lua_newtable(l);lua_pushinteger(l,id);lua_setfield(l,-2,"__thread");bound(l,56,-1);lua_setfield(l,-2,"terminate");lua_pushvalue(l,-1);lua_xmove(l,co,1);for(int i=2;i<=count;++i){lua_pushvalue(l,i);lua_xmove(l,co,1);}threads[id]={co,reference,count,quint64(clock.elapsed())};return 1;}
        if(op==56){lua_getfield(l,1,"__thread");int id=int(lua_tointeger(l,-1));lua_pop(l,1);if(threads.contains(id)){luaL_unref(l,LUA_REGISTRYINDEX,threads[id].reference);threads.remove(id);}return 0;}
        if(op==25){int id=++scanId;auto scan=std::make_shared<MemScan>();scan->scan=std::make_unique<ScanSession>();scans[id]=scan;lua_newtable(l);lua_pushinteger(l,id);lua_setfield(l,-2,"__scan");bound(l,51,-1);lua_setfield(l,-2,"firstScan");bound(l,52,-1);lua_setfield(l,-2,"nextScan");bound(l,50,-1);lua_setfield(l,-2,"waitTillDone");bound(l,53,-1);lua_setfield(l,-2,"destroy");return 1;}
        if(op==26){lua_getfield(l,1,"__scan");int id=int(lua_tointeger(l,-1));lua_pop(l,1);if(!scans.contains(id))throw QString("Invalid MemScan object.");lua_newtable(l);lua_pushinteger(l,id);lua_setfield(l,-2,"__scan");bound(l,54,-1);lua_setfield(l,-2,"initialize");bound(l,50,-1);lua_setfield(l,-2,"destroy");return 1;}
        if(op==40){auto &r=record(l);auto key=str(l,2);if(key=="Description")push(l,r.description);else if(key=="Address")push(l,r.expression);else if(key=="Type")lua_pushinteger(l,int(r.value.type));else if(key=="Active")lua_pushboolean(l,r.active||r.frozen);else if(key=="Value"){QString e;auto a=w.resolve(r.expression,e,r.offsets);push(l,e.isEmpty()?Decode(w.service->read(a,Width(r.value)).bytes,r.value):"??");}else if(key=="destroy")bound(l,55,1);else lua_pushnil(l);return 1;}
        if(op==41){auto &r=record(l);auto key=str(l,2);if(key=="Description")r.description=str(l,3);else if(key=="Address")r.expression=str(l,3);else if(key=="Type")r.value.type=ValueType(std::clamp(int(lua_tointeger(l,3)),0,8));else if(key=="Value"){QString e;auto a=w.resolve(r.expression,e,r.offsets);auto data=Encode(str(l,3),r.value,e);if(!e.isEmpty()||!w.patch(a,data,e))throw e;}else if(key=="Active"){bool on=lua_toboolean(l,3);QString e;if(!r.script.isEmpty()){if(r.scriptKind=="aa"){if(!assemble(r.script,on,r.id,e))throw e;r.active=on;}else throw QString("Use the Lua editor to run Lua records.");}else{auto a=w.resolve(r.expression,e,r.offsets);if(!e.isEmpty())throw e;r.frozenValue=w.service->read(a,Width(r.value)).bytes;r.frozen=on;}}else throw QString("Unsupported MemoryRecord property: "+key);return 0;}
        if(op==42||op==43||op==44||op==45){if(op==44){AddressRecord r;r.id=QUuid::createUuid().toString(QUuid::WithoutBraces);r.description="New address";w.records.append(r);recordObject(l,r.id);return 1;}int arg=lua_istable(l,1)?2:1;if(op==45)arg=2;if(op==43){auto name=str(l,arg);for(auto &r:w.records)if(r.description==name){recordObject(l,r.id);return 1;}}else{int index=int(luaL_checkinteger(l,arg));if(index>=0&&index<w.records.size()){recordObject(l,w.records[index].id);return 1;}}lua_pushnil(l);return 1;}
        if(op==46||op==47){lua_getfield(l,1,"__timer");int id=int(lua_tointeger(l,-1));lua_pop(l,1);auto &t=timers[id];auto k=str(l,2);if(op==46){if(k=="Interval")t.interval=std::max<quint64>(1,luaL_checkinteger(l,3));else if(k=="Enabled")t.enabled=lua_toboolean(l,3);else if(k=="OnTimer"){if(t.callback!=LUA_NOREF)luaL_unref(l,LUA_REGISTRYINDEX,t.callback);lua_pushvalue(l,3);t.callback=luaL_ref(l,LUA_REGISTRYINDEX);}else throw QString("Unsupported Timer property: "+k);t.next=clock.elapsed()+t.interval;return 0;}if(k=="Interval")lua_pushinteger(l,t.interval);else if(k=="Enabled")lua_pushboolean(l,t.enabled);else if(k=="destroy")bound(l,48,1);else lua_pushnil(l);return 1;}
        if(op==48){lua_getfield(l,1,"__timer");int id=int(lua_tointeger(l,-1));if(timers.contains(id)&&timers[id].callback!=LUA_NOREF)luaL_unref(l,LUA_REGISTRYINDEX,timers[id].callback);timers.remove(id);return 0;}
        if(op==50)return 0;
        if(op>=51&&op<=54){lua_getfield(l,1,"__scan");int id=int(lua_tointeger(l,-1));lua_pop(l,1);if(!scans.contains(id))throw QString("MemScan object was destroyed.");auto s=scans[id];if(op==53){scans.remove(id);return 0;}if(op==54){lua_pushinteger(l,s->scan->count());lua_setfield(l,1,"Count");lua_newtable(l);auto rows=s->scan->page(0,10000);for(int i=0;i<rows.size();++i){push(l,QString::number(rows[i].address,16));lua_rawseti(l,-2,i);}lua_setfield(l,1,"Address");return 0;}
            ScanRequest r;r.mode=ScanMode(std::clamp(int(luaL_checkinteger(l,2)),0,10));if(op==51){s->spec.type=ValueType(std::clamp(int(luaL_checkinteger(l,3)),0,8));r.value=s->spec;r.first=lua_isnil(l,5)?QString():str(l,5);r.second=lua_isnil(l,6)?QString():str(l,6);r.start=lua_isnil(l,7)?0:address(l,7);r.end=lua_isnil(l,8)?~Address(0):address(l,8);}else{r.value=s->spec;r.first=lua_isnil(l,4)?QString():str(l,4);r.second=lua_isnil(l,5)?QString():str(l,5);}r.alignment=Width(r.value);if(!s->scan->scan(*w.service,r,op==51,cancelled,{},s->error))throw s->error;return 0;
        }
        if(op==55){auto id=record(l).id;w.records.removeIf([&](auto &r){return r.id==id;});return 0;}
        throw QString("Unsupported CE Lua API.");
    }
    bool runLua(QString source,QString &out,QString &error){std::lock_guard lock(mutex);error.clear();init();if(nesting>8){error="Lua/AA recursion exceeds 8.";return false;}++nesting;const int top=lua_gettop(L);auto b=source.toUtf8();output.clear();int status=luaL_loadbuffer(L,b.constData(),b.size(),"workbench");if(!status)status=lua_pcall(L,0,LUA_MULTRET,0);if(status){error=QString::fromUtf8(lua_tostring(L,-1));}out=output;lua_settop(L,top);--nesting;return status==LUA_OK;}
    bool assemble(QString source,bool enable,QString id,QString &error){
        std::lock_guard lock(mutex);error.clear();if(enable&&enabled.contains(id)){error="Script is already enabled.";return false;}if(!enable&&!enabled.contains(id)){error="Script is not enabled.";return false;}
        if(!enable){auto &data=enabled[id];auto target=w.service->target();if(target.pid!=data.target.pid||target.created!=data.target.created||target.generation!=data.target.generation){error="Script belongs to another target session.";return false;}
            if(!data.disabled){for(auto i=data.patches.crbegin();i!=data.patches.crend();++i)if(w.service->read(i->address,i->after.size()).bytes!=i->after){error="Script bytes changed; disable would overwrite another patch.";return false;}
                QStringList disable;bool section=false;
                for(auto line:data.source.split('\n')){auto clean=trimComment(line);if(clean.compare("[DISABLE]",Qt::CaseInsensitive)==0){section=true;continue;}if(!section||clean.isEmpty())continue;auto cleanup=QRegularExpression("^(dealloc|unregistersymbol)\\((.*)\\)$",QRegularExpression::CaseInsensitiveOption).match(clean);if(cleanup.hasMatch()){for(auto name:args(cleanup.captured(2))){if(cleanup.captured(1).compare("dealloc",Qt::CaseInsensitive)==0&&!data.allocations.contains(name)){error="Cannot deallocate an allocation owned by another script: "+name;return false;}}continue;}disable.append(line);}
                if(disable.isEmpty()){QVector<Patch> restored;for(auto i=data.patches.crbegin();i!=data.patches.crend();++i){if(!w.patch(i->address,i->before,error,false)){QString ignored;for(auto p=restored.crbegin();p!=restored.crend();++p)w.patch(p->address,p->after,ignored,false);return false;}restored.append(*i);}}
                else{QStringList preamble;for(auto it=data.definitions.cbegin();it!=data.definitions.cend();++it)preamble.append("define("+it.key()+","+it.value()+")");const auto temporaryId=id+":disable:"+QUuid::createUuid().toString();if(!assemble((preamble+disable).join('\n'),true,temporaryId,error))return false;enabled.remove(temporaryId);}
                data.disabled=true;
            }
            const auto allocationNames=data.allocations.keys();for(auto name:allocationNames){if(!w.service->release(data.allocations[name],error))return false;data.allocations.remove(name);if(data.priorSymbols.contains(name))w.symbols[name]=data.priorSymbols[name];else w.symbols.remove(name);}
            for(auto &name:data.symbols){if(data.priorSymbols.contains(name))w.symbols[name]=data.priorSymbols[name];else w.symbols.remove(name);}enabled.remove(id);return true;
        }
        Enabled data;data.source=source;data.target=w.service->target();data.priorSymbols=w.symbols;const auto originalSymbols=w.symbols;auto rollback=[&]{QString e;for(auto i=data.patches.crbegin();i!=data.patches.crend();++i)w.patch(i->address,i->before,e,false);for(auto a:data.allocations)w.service->release(a,e);w.symbols=originalSymbols;};
        QStringList lines;int section=0;bool anySections=source.contains("[ENABLE]",Qt::CaseInsensitive);bool luaSection=false;QString luaSource;
        for(auto raw:source.split('\n')){auto line=trimComment(raw);if(line.compare("[ENABLE]",Qt::CaseInsensitive)==0){section=1;continue;}if(line.compare("[DISABLE]",Qt::CaseInsensitive)==0){section=2;continue;}if(anySections&&section==2)continue;if(line.compare("{$lua}",Qt::CaseInsensitive)==0){luaSection=true;continue;}if(line.compare("{$asm}",Qt::CaseInsensitive)==0){if(!luaSource.isEmpty()){QString out;if(!runLua(luaSource,out,error)){rollback();return false;}luaSource.clear();}luaSection=false;continue;}if(luaSection){luaSource+=raw+'\n';continue;}if(!line.isEmpty())lines.append(line);}
        if(!luaSource.isEmpty()){QString out;if(!runLua(luaSource,out,error)){rollback();return false;}}
        QMap<QString,QString> definitions;QMap<QString,Address> labels;QStringList code;
        auto replace=[&](QString text,bool numeric){for(auto it=definitions.cbegin();it!=definitions.cend();++it)text.replace(QRegularExpression("\\b"+QRegularExpression::escape(it.key())+"\\b"),it.value());auto syms=w.symbols;for(auto it=labels.cbegin();it!=labels.cend();++it)syms[it.key()]=it.value();QStringList keys=syms.keys();std::sort(keys.begin(),keys.end(),[](auto a,auto b){return a.size()>b.size();});for(auto &key:keys)text.replace(QRegularExpression("(?<![A-Za-z0-9_])"+QRegularExpression::escape(key)+"(?![A-Za-z0-9_])"),"0x"+QString::number(syms[key],16));return numeric?ceNumbers(text):text;};
        for(auto line:lines){auto match=QRegularExpression("^([A-Za-z]+)\\((.*)\\)$").match(line);if(!match.hasMatch()){code.append(line);continue;}auto op=match.captured(1).toLower();auto a=args(match.captured(2));
            if(op=="define"&&a.size()==2){definitions[a[0]]=a[1];data.definitions[a[0]]=a[1];continue;}
            if(op=="label"&&a.size()==1){labels[a[0]]=0x10000;continue;}
            if(op=="registersymbol"){for(auto &name:a)data.symbols.append(name);continue;}
            if(op=="alloc"&&(a.size()==2||a.size()==3)){QString e;auto size=replace(a[1],false).toULongLong(nullptr,16);Address nearAddress=a.size()==3?w.resolve(replace(a[2],false),e):0;auto address=w.service->allocate(size,nearAddress,error);if(!address){rollback();return false;}data.allocations[a[0]]=address;w.symbols[a[0]]=address;continue;}
            if((op=="aobscan"&&a.size()==2)||(op=="aobscanmodule"&&a.size()==3)){auto hits=aob(w,a.last(),a.size()==3?a[1]:QString(),cancelled,error);if(!error.isEmpty()||hits.isEmpty()){if(error.isEmpty())error="AOB signature was not found: "+a[0];rollback();return false;}w.symbols[a[0]]=hits[0];data.symbols.append(a[0]);continue;}
            if(op=="assert"&&a.size()==2){QByteArray query,mask;auto at=w.resolve(replace(a[0],false),error);if(!error.isEmpty()||!ParsePattern(a[1],query,mask,error)){rollback();return false;}auto got=w.service->read(at,query.size());bool ok=got.bytes.size()==query.size();if(ok)for(int i=0;i<query.size();++i)if((got.bytes[i]&mask[i])!=(query[i]&mask[i]))ok=false;if(!ok){error="AA assert failed at "+a[0];rollback();return false;}continue;}
            if(op=="readmem"){code.append(line);continue;}
            error="Unsupported AA directive: "+op;rollback();return false;
        }
        QVector<Patch> plan;bool stable=false;QMap<QString,Address> oldLabels;
        for(int pass=0;pass<24&&!cancelled;++pass){Address cursor=0;plan.clear();oldLabels=labels;
            for(auto line:code){if(cancelled)break;if(line.endsWith(':')){auto label=line.left(line.size()-1);if(labels.contains(label)){labels[label]=cursor;continue;}cursor=w.resolve(replace(label,false),error);if(!error.isEmpty())break;continue;}if(!cursor){error="AA instruction has no target address.";break;}
                QByteArray b;auto readmem=QRegularExpression("^readmem\\((.*)\\)$",QRegularExpression::CaseInsensitiveOption).match(line);
                if(readmem.hasMatch()){auto a=args(readmem.captured(1));if(a.size()!=2){error="readmem requires an address and length.";break;}auto address=w.resolve(replace(a[0],false),error);auto length=a[1].toUInt(nullptr,16);auto got=w.service->read(address,length);b=got.bytes;if(b.size()!=length){error="readmem could not read the requested bytes.";break;}}
                else{auto dataLine=QRegularExpression("^(db|dw|dd|dq)\\s+(.+)$",QRegularExpression::CaseInsensitiveOption).match(line);
                    if(dataLine.hasMatch()){int width=dataLine.captured(1).toLower()=="db"?1:dataLine.captured(1).toLower()=="dw"?2:dataLine.captured(1).toLower()=="dd"?4:8;auto text=dataLine.captured(2);auto tokens=text.contains(',')?args(text):text.split(QRegularExpression("\\s+"),Qt::SkipEmptyParts);
                        for(auto &t:tokens){if(t.startsWith('\'')&&t.endsWith('\'')&&width==1){b.append(t.mid(1,t.size()-2).toUtf8());continue;}ValueSpec spec;spec.type=width==1?ValueType::U8:width==2?ValueType::U16:width==4?ValueType::U32:ValueType::U64;spec.hex=true;QString v=replace(t,false);if(v.startsWith("(float)")){spec.type=ValueType::Float;v=v.mid(7);}else if(v.startsWith("(double)")){spec.type=ValueType::Double;v=v.mid(8);}b.append(Encode(v,spec,error));if(!error.isEmpty())break;}}
                    else b=ScriptRuntime::instruction(replace(line,true),cursor,w.service->target().pointerSize*8,error);
                }
                if(!error.isEmpty())break;if(!plan.isEmpty()&&plan.back().address+quint64(plan.back().after.size())==cursor)plan.back().after.append(b);else plan.append({cursor,{},b});cursor+=b.size();
            }
            if(!error.isEmpty())break;if(labels==oldLabels){stable=true;break;}
        }
        if(cancelled)error="AA cancelled.";else if(!stable&&error.isEmpty())error="AA labels did not converge.";
        if(!error.isEmpty()){rollback();return false;}
        for(auto &p:plan){auto got=w.service->read(p.address,p.after.size());if(got.bytes.size()!=p.after.size()){error="Cannot capture all AA patch bytes.";rollback();return false;}p.before=got.bytes;}
        for(auto &p:plan){if(!w.patch(p.address,p.after,error,false)){rollback();return false;}data.patches.append(p);}
        for(auto &s:data.symbols){if(labels.contains(s))w.symbols[s]=labels[s];else if(!w.symbols.contains(s)){error="Cannot register undefined symbol: "+s;rollback();return false;}}
        enabled[id]=data;return true;
    }
};
ScriptRuntime::ScriptRuntime(Workspace &w):P(std::make_unique<Impl>(w)){}
ScriptRuntime::~ScriptRuntime(){reset();}
QByteArray ScriptRuntime::instruction(const QString &source,Address address,int bits,QString &error){
    error.clear();if(bits!=32&&bits!=64){error="Assembly mode must be 32 or 64 bits.";return {};}
    asmjit::Environment env;env.set_arch(bits==32?asmjit::Arch::kX86:asmjit::Arch::kX64);asmjit::CodeHolder code;auto status=code.init(env,address);asmjit::x86::Assembler assembler(&code);auto b=source.toUtf8();if(status==asmjit::Error::kOk)status=asmtk::AsmParser(&assembler).parse(b.constData(),b.size());if(status==asmjit::Error::kOk)status=code.flatten();if(status==asmjit::Error::kOk)status=code.relocate_to_base(address);if(status!=asmjit::Error::kOk){error=QString("Assembly failed: %1 — %2").arg(QString::fromUtf8(asmjit::DebugUtils::error_as_string(status)),source);return {};}QByteArray out(int(code.code_size()),0);status=code.copy_flattened_data(out.data(),out.size());if(status!=asmjit::Error::kOk){error="Assembly relocation failed.";return {};}return out;
}
bool ScriptRuntime::assemble(const QString &s,bool enable,const QString &id,QString &e){P->cancelled=false;return P->assemble(s,enable,id,e);}
bool ScriptRuntime::lua(const QString &s,QString &out,QString &e){P->cancelled=false;return P->runLua(s,out,e);}
void ScriptRuntime::cancel(){P->cancelled=true;}
void ScriptRuntime::tick(){
    std::unique_lock lock(P->mutex,std::try_to_lock);if(!lock||!P->L||P->cancelled)return;
    auto taskIds=P->threads.keys();for(auto id:taskIds){if(!P->threads.contains(id))continue;auto task=P->threads[id];if(quint64(P->clock.elapsed())<task.next)continue;int status=lua_resume(task.state,P->L,task.arguments);if(status==LUA_YIELD){auto delay=lua_gettop(task.state)?std::clamp<lua_Integer>(lua_tointeger(task.state,-1),0,60000):0;lua_settop(task.state,0);if(P->threads.contains(id)){P->threads[id].arguments=0;P->threads[id].next=P->clock.elapsed()+delay;}}
        else {if(status!=LUA_OK)P->output+=QString::fromUtf8(lua_tostring(task.state,-1));if(P->threads.contains(id)){luaL_unref(P->L,LUA_REGISTRYINDEX,task.reference);P->threads.remove(id);}}}
    auto keys=P->timers.keys();for(auto id:keys){if(!P->timers.contains(id))continue;auto &t=P->timers[id];if(!t.enabled||t.callback==LUA_NOREF||quint64(P->clock.elapsed())<t.next)continue;t.next=P->clock.elapsed()+t.interval;lua_rawgeti(P->L,LUA_REGISTRYINDEX,t.callback);if(lua_pcall(P->L,0,0,0)!=LUA_OK){P->output+=QString::fromUtf8(lua_tostring(P->L,-1));lua_pop(P->L,1);if(P->timers.contains(id))P->timers[id].enabled=false;}}
}
bool ScriptRuntime::reset(QString *error){
    P->cancelled=true;
    std::lock_guard lock(P->mutex);
    P->cancelled=false;
    QStringList errors;
    if(P->w.service->alive()){
        const auto keys=P->enabled.keys();
        for(const auto &id:keys){QString e;if(!P->assemble({},false,id,e))errors.append(id+": "+e);}
    }else P->enabled.clear(); // 没有分配或补丁能够在其目标进程中幸存下来。
    if(P->L)lua_close(P->L);
    P->L=nullptr;P->timers.clear();P->scans.clear();P->threads.clear();P->cancelled=true;
    if(error)*error=errors.join('\n');
    return errors.isEmpty();
}
}
