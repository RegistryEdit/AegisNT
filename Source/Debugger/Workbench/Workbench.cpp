#include "Workbench.h"
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStorageInfo>
#include <QUuid>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <set>

namespace AegisNT::Workbench {
namespace {
template<class T> T number(const QByteArray &b) { T v{}; if (b.size() >= sizeof(T)) memcpy(&v, b.constData(), sizeof(T)); return v; }
template<class T> QByteArray bytes(T v) { return QByteArray(reinterpret_cast<const char *>(&v), sizeof(v)); }
quint64 integer(const QByteArray &b) { quint64 v = 0; memcpy(&v, b.constData(), std::min<qsizetype>(8, b.size())); return v; }
qint64 signedInteger(const QByteArray &b) { quint64 v = integer(b); if (b.size() < 8 && !b.isEmpty() && (quint8(b.back()) & 0x80)) v |= ~quint64(0) << (b.size() * 8); return qint64(v); }
bool isFloat(ValueType t) { return t == ValueType::Float || t == ValueType::Double; }
bool isNumber(ValueType t) { return int(t) <= int(ValueType::Double); }
int compare(const QByteArray &a, const QByteArray &b, const ValueSpec &s) {
    if (s.type == ValueType::Float) { const auto x = number<float>(a), y = number<float>(b); return std::isnan(x) || std::isnan(y) ? 2 : x < y ? -1 : x > y ? 1 : 0; }
    if (s.type == ValueType::Double) { const auto x = number<double>(a), y = number<double>(b); return std::isnan(x) || std::isnan(y) ? 2 : x < y ? -1 : x > y ? 1 : 0; }
    if (s.signedValue) { const auto x = signedInteger(a), y = signedInteger(b); return x < y ? -1 : x > y ? 1 : 0; }
    const auto x = integer(a), y = integer(b); return x < y ? -1 : x > y ? 1 : 0;
}
bool difference(const QByteArray &now, const QByteArray &old, const QByteArray &delta, const ValueSpec &s, bool increase) {
    if (s.type == ValueType::Float) return increase ? number<float>(now) - number<float>(old) == number<float>(delta) : number<float>(old) - number<float>(now) == number<float>(delta);
    if (s.type == ValueType::Double) return increase ? number<double>(now) - number<double>(old) == number<double>(delta) : number<double>(old) - number<double>(now) == number<double>(delta);
    const auto a = integer(increase ? now : old), b = integer(increase ? old : now);
    if (!s.signedValue) return a >= b && a - b == integer(delta);
    const auto x = signedInteger(increase ? now : old), y = signedInteger(increase ? old : now), d = signedInteger(delta);
    if (d < 0 || x < y) return false;
    return quint64(x) - quint64(y) == quint64(d);
}
QJsonObject recordJson(const AddressRecord &r) {
    auto o = r.preserved; QJsonArray offsets;
    for (auto v : r.offsets) offsets.append(QString::number(v));
    o["id"] = r.id; o["parent"] = r.parent; o["description"] = r.description; o["expression"] = r.expression;
    o["type"] = int(r.value.type); o["length"] = r.value.length; o["hex"] = r.value.hex; o["signed"] = r.value.signedValue;
    o["offsets"] = offsets; o["script"] = r.script; o["scriptKind"] = r.scriptKind; o["group"] = r.group; o["hotkey"] = r.hotkey;
    return o;
}
AddressRecord fromJson(const QJsonObject &o) {
    AddressRecord r; r.preserved = o; r.id = o["id"].toString(); if (r.id.isEmpty()) r.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    r.parent = o["parent"].toString(); r.description = o["description"].toString(); r.expression = o["expression"].toString();
    r.value.type = ValueType(std::clamp(o["type"].toInt(2), 0, 8)); r.value.length = std::clamp(o["length"].toInt(4), 1, 65536);
    r.value.hex = o["hex"].toBool(); r.value.signedValue = o["signed"].toBool();
    for (auto a : o["offsets"].toArray()) r.offsets.append(a.toString().toLongLong());
    r.script = o["script"].toString(); r.scriptKind = o["scriptKind"].toString(); r.group = o["group"].toBool(); r.hotkey = o["hotkey"].toString();
    return r;
}
QString quote(QString text) { if (text.startsWith('"') && text.endsWith('"')) text = text.mid(1, text.size() - 2); return text; }
}
int Width(const ValueSpec &s) { constexpr int w[] = {1,2,4,8,4,8}; return int(s.type) < 6 ? w[int(s.type)] : s.type == ValueType::Unicode ? s.length * 2 : s.length; }
QString TypeName(ValueType t) { return QStringList{"Byte","2 Bytes","4 Bytes","8 Bytes","Float","Double","String","Unicode","Array of byte"}.value(int(t)); }
bool ParsePattern(const QString &text, QByteArray &b, QByteArray &m, QString &error) {
    b.clear(); m.clear(); error.clear();
    for (auto token : text.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts)) {
        if (token == "?") token = "??";
        if (token.size() != 2) { error = "AOB tokens must contain two hex digits or wildcards."; return false; }
        int v = 0, mask = 0;
        for (const QChar c : token) { v <<= 4; mask <<= 4; if (c == '?') continue; bool ok; auto n = QString(c).toInt(&ok,16); if (!ok) { error = "Invalid AOB token: " + token; return false; } v |= n; mask |= 15; }
        b.append(char(v)); m.append(char(mask));
    }
    if (b.isEmpty() || b.size() > 65536) { error = "Enter between 1 and 65536 AOB bytes."; return false; }
    return true;
}
QByteArray Encode(const QString &text, const ValueSpec &s, QString &error) {
    error.clear(); bool ok = false;
    if (s.type == ValueType::String) return text.toUtf8();
    if (s.type == ValueType::Unicode) return QByteArray(reinterpret_cast<const char *>(text.utf16()), text.size()*2);
    if (s.type == ValueType::Bytes) { QByteArray b,m; if (!ParsePattern(text,b,m,error)) return {}; for (auto c : m) if (quint8(c) != 255) { error = "Wildcards are valid in scans, not writes."; return {}; } return b; }
    if (s.type == ValueType::Float) { const float v = text.toFloat(&ok); if (ok) return bytes(v); }
    else if (s.type == ValueType::Double) { const double v = text.toDouble(&ok); if (ok) return bytes(v); }
    else {
        const auto input = text.trimmed(); const bool hex = s.hex || input.startsWith("0x",Qt::CaseInsensitive);
        if (s.signedValue && !hex) { qint64 v = input.toLongLong(&ok,10); const int n = Width(s)*8; if (ok && (n == 64 || (v >= -(qint64(1) << (n-1)) && v < (qint64(1) << (n-1))))) return bytes(v).left(Width(s)); }
        else { quint64 v = input.toULongLong(&ok, hex ? 16 : 10); if (ok && (Width(s) == 8 || v < (quint64(1) << (Width(s)*8)))) return bytes(v).left(Width(s)); }
    }
    error = "Value is invalid or outside the selected type's range."; return {};
}
QString Decode(const QByteArray &b, const ValueSpec &s) {
    if (b.size() < Width(s)) return "??";
    if (s.type == ValueType::String) return QString::fromUtf8(b);
    if (s.type == ValueType::Unicode) { QString r; for (int i=0; i+1<b.size(); i+=2) r.append(QChar(quint16(quint8(b[i])) | quint16(quint8(b[i+1])) << 8)); return r; }
    if (s.type == ValueType::Bytes) return QString::fromLatin1(b.toHex(' ')).toUpper();
    if (s.type == ValueType::Float) return QString::number(number<float>(b),'g',9);
    if (s.type == ValueType::Double) return QString::number(number<double>(b),'g',17);
    return s.hex ? QString::number(integer(b),16).toUpper() : s.signedValue ? QString::number(signedInteger(b)) : QString::number(integer(b));
}

ScanSession::ScanSession(QString dir) {
    if (dir.isEmpty()) dir = QDir::tempPath() + "/AegisNT-scans";
    Directory = QDir(dir).filePath(QUuid::createUuid().toString(QUuid::WithoutBraces));
}
ScanSession::~ScanSession() { clear(); QDir().rmdir(Directory); }
void ScanSession::clear() { if (!Current.isEmpty()) QFile::remove(Current); if (!Previous.isEmpty()) QFile::remove(Previous); Current.clear(); Previous.clear(); Count = PreviousCount = 0; Identity = {}; }
bool ScanSession::undo() { if (Previous.isEmpty()) return false; std::swap(Current,Previous); std::swap(Count,PreviousCount); return true; }
QVector<ScanRow> ScanSession::page(quint64 off, int limit) const {
    QVector<ScanRow> out; QFile f(Current); const int w = Width(Spec), stride = 8+2*w;
    if (!f.open(QIODevice::ReadOnly) || off >= Count || off > quint64(std::numeric_limits<qint64>::max()/stride)) return out;
    f.seek(qint64(off*stride)); auto block = f.read(qint64(std::min<quint64>(Count-off,std::clamp(limit,1,10000)))*stride);
    for (int i=0; i+stride<=block.size(); i+=stride) out.append({number<Address>(block.mid(i,8)),block.mid(i+8,w),block.mid(i+8+w,w)});
    return out;
}
bool ScanSession::scan(IMemoryWorkbenchService &svc, const ScanRequest &r, bool first, std::atomic_bool &cancel,
                       const std::function<void(ScanProgress)> &progress, QString &error) {
    error.clear(); const auto target = svc.target();
    if (!target.pid || !svc.alive()) { error = "Select a running process first."; return false; }
    if (!first && (Current.isEmpty() || target.created != Identity.created || target.pid != Identity.pid || target.generation != Identity.generation)) { error = "Start a first scan for this process."; return false; }
    if (!first && (r.value.type != Spec.type || r.value.signedValue != Spec.signedValue || Width(r.value) != Width(Spec))) { error = "Value type and length must match the first scan."; return false; }
    if (r.start > r.end || !r.alignment || r.alignment > 65536) { error = "Invalid scan range or alignment."; return false; }
    if (first && int(r.mode) > int(ScanMode::Unknown)) { error = "This comparison requires a previous scan."; return false; }
    QByteArray query, mask, upper;
    const bool needsValue = r.mode == ScanMode::Exact || r.mode == ScanMode::Between || r.mode == ScanMode::Greater || r.mode == ScanMode::Less || r.mode == ScanMode::IncreasedBy || r.mode == ScanMode::DecreasedBy;
    if (needsValue) { if (r.value.type == ValueType::Bytes && r.mode == ScanMode::Exact) { if (!ParsePattern(r.first,query,mask,error)) return false; } else query = Encode(r.first,r.value,error); if (!error.isEmpty()) return false; }
    if (r.mode == ScanMode::Between) { upper = Encode(r.second,r.value,error); if (!error.isEmpty()) return false; }
    const int w = Width(r.value);
    if (w < 1 || w > 65536 || (needsValue && query.size() != w)) { error = "Scan length does not match the value."; return false; }
    if (!isNumber(r.value.type) && r.mode != ScanMode::Exact && r.mode != ScanMode::Unknown && r.mode != ScanMode::Changed && r.mode != ScanMode::Unchanged) { error = "This comparison requires a numeric value type."; return false; }
    if (r.mode == ScanMode::Between && compare(query,upper,r.value)>0) { error = "Range minimum exceeds maximum."; return false; }
    auto keep = [&](const QByteArray &b, const QByteArray &old) {
        switch(r.mode) {
        case ScanMode::Unknown: return true;
        case ScanMode::Exact: if (!mask.isEmpty()) { for(int i=0;i<w;++i) if ((b[i]&mask[i]) != (query[i]&mask[i])) return false; return true; } return isNumber(r.value.type) ? compare(b,query,r.value)==0 : b==query;
        case ScanMode::Between: return compare(b,query,r.value)>=0 && compare(b,upper,r.value)<=0 && compare(b,query,r.value)!=2;
        case ScanMode::Greater: return compare(b,query,r.value)==1;
        case ScanMode::Less: return compare(b,query,r.value)==-1;
        case ScanMode::Changed: return b!=old;
        case ScanMode::Unchanged: return b==old;
        case ScanMode::Increased: return compare(b,old,r.value)==1;
        case ScanMode::Decreased: return compare(b,old,r.value)==-1;
        case ScanMode::IncreasedBy: return difference(b,old,query,r.value,true);
        case ScanMode::DecreasedBy: return difference(b,old,query,r.value,false);
        } return false;
    };
    if (!QDir().mkpath(Directory)) { error = "Cannot create scan cache."; return false; }
    const auto path = QDir(Directory).filePath(QUuid::createUuid().toString(QUuid::WithoutBraces)+".scan");
    QFile out(path); if (!out.open(QIODevice::WriteOnly)) { error=out.errorString(); return false; }
    QByteArray buffer; buffer.reserve(2<<20); ScanProgress state;
    auto flush = [&] { if (!buffer.isEmpty() && out.write(buffer)!=buffer.size()) { error = out.errorString(); return false; } buffer.clear(); return true; };
    auto append = [&](Address a, const QByteArray &old, const QByteArray &b) { buffer.append(bytes(a)); buffer.append(old); buffer.append(b); ++state.matches; return buffer.size() < (1<<20) || flush(); };
    auto notify = [&] { if (progress) progress(state); };
    if (first) {
        auto regions = svc.regions(error);
        constexpr quint64 chunk = 1<<20;
        for (const auto &region : regions) {
            if (!error.isEmpty() || cancel) break;
            if (!region.readable || (r.writableOnly && !region.writable) || (r.executableOnly && !region.executable) || !region.size) continue;
            const Address begin = std::max(region.base,r.start), last = std::min(region.base+region.size-1,r.end);
            if (begin > last || region.base+region.size < region.base) continue;
            QByteArray tail; Address tailEnd = 0;
            for (Address a=begin; a<=last && !cancel && error.isEmpty();) {
                const quint64 amount=std::min(chunk,last-a+1); auto got=svc.read(a,amount); state.bytes += got.bytes.size(); state.address=a;
                if (tailEnd!=a) tail.clear(); const Address origin=a-tail.size(); const QByteArray joined=tail+got.bytes;
                quint64 i=(r.alignment-origin%r.alignment)%r.alignment;
                for (; i+quint64(w)<=quint64(joined.size()); i+=r.alignment) { if ((i&4095)==0 && cancel) break; const auto value=joined.mid(i,w); if (keep(value,{}) && !append(origin+i,value,value)) break; }
                const bool full=got.bytes.size()==amount;
                tail=!got.bytes.isEmpty()?joined.right(std::min(w-1,int(joined.size()))):QByteArray(); tailEnd=a+got.bytes.size();
                if (!full) { // 逐页重试未读部分，而不是丢失整个 MiB。
                    Address retry=a+got.bytes.size(); const Address end=a+amount;
                    retry = std::min(end,(retry+4095)&~Address(4095));
                    if (retry==a) retry=std::min(end,a+4096);
                    a=retry;
                } else a+=amount;
                notify(); if (a==0) break;
            }
        }
    } else {
        QFile input(Current); if (!input.open(QIODevice::ReadOnly)) error=input.errorString();
        const int stride=8+2*w; QByteArray cached; Address cachedBase=~Address(0);
        while (error.isEmpty() && !input.atEnd() && !cancel) {
            auto block=input.read(qint64(stride)*4096);
            if (block.size()%stride) { error="Scan cache is truncated."; break; }
            for (int i=0;i<block.size() && !cancel;i+=stride) {
                const auto a=number<Address>(block.mid(i,8)); const auto old=block.mid(i+8+w,w);
                if (a < r.start || a>r.end || quint64(w-1)>r.end-a) continue;
                const auto base=a&~Address(65535);
                if (base!=cachedBase || a-base+quint64(w)>quint64(cached.size())) { auto got=svc.read(base,65536+quint64(w)-1); state.bytes+=got.bytes.size(); cached=got.bytes; cachedBase=base; }
                const auto offset=a-cachedBase;
                if (offset+quint64(w)>quint64(cached.size())) { auto got=svc.read(a,w); state.bytes+=got.bytes.size(); if (got.bytes.size()==w && keep(got.bytes,old) && !append(a,old,got.bytes)) break; }
                else { const auto value=cached.mid(offset,w); if (keep(value,old) && !append(a,old,value)) break; }
                state.address=a;
            } notify();
        }
    }
    const auto finalTarget=svc.target();
    if (!cancel && error.isEmpty() && (!svc.alive()||finalTarget.pid!=target.pid||finalTarget.created!=target.created||finalTarget.generation!=target.generation)) error="Target exited or changed during scanning.";
    if (!cancel && error.isEmpty()) flush();
    out.close();
    if (cancel || !error.isEmpty()) { QFile::remove(path); if (cancel) error="Cancelled; previous results retained."; return false; }
    if (first) clear(); else if (!Previous.isEmpty()) QFile::remove(Previous);
    Previous=Current; PreviousCount=Count; Current=path; Count=state.matches; Spec=r.value; Identity=target; notify(); return true;
}

Workspace::Workspace(std::shared_ptr<IMemoryWorkbenchService> s) : service(std::move(s)) {}
Address Workspace::resolve(QString expression, QString &error, const QVector<qint64> &offsets) {
    error.clear(); expression=expression.trimmed();
    if (expression.isEmpty()) { error="Address is empty."; return 0; }
    // CE 地址表达式：带引号的模块/符号、+/- 十六进制偏移量和[取消引用]。
    int pos=0, nesting=0; std::function<Address()> sum, atom;
    atom=[&]() -> Address {
        while(pos<expression.size() && expression[pos].isSpace()) ++pos;
        if (++nesting>32) { error="Address expression nesting exceeds 32."; return 0; }
        Address v=0;
        if (pos<expression.size() && expression[pos]=='[') { ++pos; const auto p=sum(); if(pos>=expression.size() || expression[pos++]!=']') error="Missing ] in address expression.";
            if(error.isEmpty()) { auto b=service->read(p,service->target().pointerSize); if(b.bytes.size()!=service->target().pointerSize) error=b.error.isEmpty()?"Cannot dereference address.":b.error; else v=integer(b.bytes); } }
        else {
            int begin=pos; bool quoted=false;
            while(pos<expression.size()) { const auto c=expression[pos]; if(c=='"') quoted=!quoted; if(!quoted && (c=='+' || c=='-' || c==']')) break; ++pos; }
            auto token=quote(expression.mid(begin,pos-begin).trimmed());
            auto found=symbols.constFind(token); if(found!=symbols.cend()) v=found.value();
            else { bool ok=false; v=token.startsWith('#')?token.mid(1).toULongLong(&ok,10):token.toULongLong(&ok,16);
                if(!ok) { QString e; const auto mods=service->modules(e); auto m=std::find_if(mods.cbegin(),mods.cend(),[&](const Module &x){return x.name.compare(token,Qt::CaseInsensitive)==0;}); if(m!=mods.cend()) v=m->base; else error="Unknown module or symbol: "+token; } }
        } --nesting; return v;
    };
    sum=[&]() -> Address { auto v=atom(); while(error.isEmpty() && pos<expression.size() && expression[pos]!=']') { const auto op=expression[pos++]; auto delta=atom(); if((op=='+' && delta>~Address(0)-v)||(op=='-' && delta>v)) {error="Address overflow.";break;} v=op=='+'?v+delta:v-delta; } return v; };
    Address result=sum(); if(error.isEmpty() && pos!=expression.size()) error="Unexpected token in address expression.";
    for (auto offset : offsets) { if(!error.isEmpty()) break; auto b=service->read(result,service->target().pointerSize); if(b.bytes.size()!=service->target().pointerSize) {error="Pointer chain is unreadable.";break;} result=integer(b.bytes); if((offset>=0 && quint64(offset)>~Address(0)-result)||(offset<0 && quint64(-(offset+1))+1>result)) {error="Pointer offset overflow.";break;} result+=offset; }
    return error.isEmpty()?result:0;
}
bool Workspace::patch(Address a, const QByteArray &data, QString &error, bool remember) {
    error.clear();if(data.isEmpty()||data.size()>64*1024*1024||a>~Address(0)-quint64(data.size())){error="Invalid patch size or address.";return false;} auto before=service->read(a,data.size()); if(before.bytes.size()!=data.size()) {error="Cannot capture original bytes: "+before.error; return false;}
    const auto identity=service->target(); quint32 old=0; bool changed=false;
    QString regionError; const auto regions=service->regions(regionError);
    if(!regionError.isEmpty()){error=regionError;return false;}
    bool mapped=false;for(const auto &r:regions) if(a>=r.base && a-r.base<r.size) {mapped=true;if(quint64(data.size())>r.size-(a-r.base)) {error="Patch crosses protection regions.";return false;}if(!r.writable){if(!service->protect(a,data.size(),0x40,old,error)) return false;changed=true;}break;}if(!mapped){error="Patch address is not mapped.";return false;}
    auto sent=service->write(a,data); auto check=service->read(a,data.size());
    bool ok=sent.ok() && sent.completed==quint64(data.size()) && check.bytes==data && service->target().generation==identity.generation;
    QString e;if(ok&&!service->flush(a,data.size(),e)){error=e;ok=false;}
    if(!ok) { auto restored=service->write(a,before.bytes); if(error.isEmpty())error="Write verification failed: "+sent.error; if(!restored.ok() || service->read(a,data.size()).bytes!=before.bytes) {error+="; restoration incomplete; recovery retained."; patches.append({a,before.bytes,service->read(a,data.size()).bytes,identity});}service->flush(a,data.size(),e); }
    if(changed) {quint32 ignored; if(!service->protect(a,data.size(),old,ignored,e)) {error+=" Protection restoration failed: "+e;ok=false;}}
    if(ok && remember) patches.append({a,before.bytes,data,identity});
    return ok;
}
bool Workspace::undoPatch(QString &error) { if(patches.isEmpty()) {error="No patch to restore.";return false;} auto p=patches.back();auto id=service->target();if(p.target.pid!=id.pid||p.target.created!=id.created||p.target.generation!=id.generation){error="Patch belongs to a different target session.";return false;} if(service->read(p.address,p.after.size()).bytes!=p.after) {error="Memory changed since the patch; restoration would overwrite newer bytes.";return false;} if(!patch(p.address,p.before,error,false)) return false; patches.removeLast(); return true; }
void Workspace::tick(QStringList &errors) {
    if(!service->alive()) {for(auto &r:records) {r.frozen=false;r.active=false;} return;}
    for(auto &r:records) if(r.frozen && !r.frozenValue.isEmpty()) {QString e; auto a=resolve(r.expression,e,r.offsets); if(e.isEmpty()) {auto sent=service->write(a,r.frozenValue);e=sent.error;if(e.isEmpty()&&(sent.completed!=quint64(r.frozenValue.size())||service->read(a,r.frozenValue.size()).bytes!=r.frozenValue))e="Freeze write verification failed.";} if(!e.isEmpty()) {r.frozen=false;errors.append(r.description+": "+e);}}
}
bool Workspace::save(const QString &path, QString &error) const {error.clear();QJsonArray list;for(auto &r:records) list.append(recordJson(r));QJsonObject marks;for(auto i=bookmarks.cbegin();i!=bookmarks.cend();++i)marks[i.key()]=i.value();QSaveFile f(path);if(!QDir().mkpath(QFileInfo(path).absolutePath()) || !f.open(QIODevice::WriteOnly)){error=f.errorString();return false;}auto b=QJsonDocument(QJsonObject{{"version",1},{"records",list},{"bookmarks",marks}}).toJson();if(f.write(b)!=b.size()||!f.commit()){error=f.errorString();return false;}return true;}
bool Workspace::load(const QString &path, QString &error) {error.clear();QFile f(path);if(!f.exists())return true;if(!f.open(QIODevice::ReadOnly)){error=f.errorString();return false;}if(f.size()>64ll*1024*1024){error="Workspace exceeds 64 MiB.";return false;}QJsonParseError pe;auto root=QJsonDocument::fromJson(f.readAll(),&pe);if(pe.error!=QJsonParseError::NoError || root.object()["version"].toInt()!=1){error="Unsupported or invalid workbench workspace.";return false;}QVector<AddressRecord> imported;QSet<QString> ids;for(auto o:root.object()["records"].toArray()){auto r=fromJson(o.toObject());if(ids.contains(r.id)){error="Duplicate address record ID.";return false;}ids.insert(r.id);imported.append(r);}for(auto &r:imported){QSet<QString> seen{r.id};auto parent=r.parent;while(!parent.isEmpty()){if(seen.contains(parent)){error="Cyclic address groups.";return false;}seen.insert(parent);auto i=std::find_if(imported.cbegin(),imported.cend(),[&](auto &v){return v.id==parent;});parent=i==imported.cend()?QString():i->parent;}}records=std::move(imported);bookmarks.clear();auto marks=root.object()["bookmarks"].toObject();for(auto i=marks.begin();i!=marks.end();++i)bookmarks[i.key()]=i.value().toString();return true;}
bool Workspace::loadCt(const QString &path, QString &error) {
    error.clear();QFile f(path); if(!f.open(QIODevice::ReadOnly)){error=f.errorString();return false;} if(f.size()>64ll*1024*1024){error="CT file exceeds 64 MiB.";return false;}
    QXmlStreamReader xml(&f); QVector<AddressRecord> imported;
    std::function<void(QString)> entry=[&](QString parent) {
        if(imported.size()>=100000){xml.raiseError("CT exceeds 100000 records.");return;}int ancestors=0;auto ancestor=parent;while(!ancestor.isEmpty()){if(++ancestors>64){xml.raiseError("CT nesting exceeds 64 groups.");return;}auto i=std::find_if(imported.cbegin(),imported.cend(),[&](auto &v){return v.id==ancestor;});ancestor=i==imported.cend()?QString():i->parent;}
        AddressRecord r;r.parent=parent;r.id=QUuid::createUuid().toString(QUuid::WithoutBraces);QJsonArray unknown;const int ownIndex=imported.size();imported.append(r);
        while(xml.readNextStartElement()) {
            auto n=xml.name().toString();
            if(n=="CheatEntries") {imported[ownIndex]=r;while(xml.readNextStartElement()) {if(xml.name()==u"CheatEntry") entry(r.id);else xml.skipCurrentElement();}}
            else if(n=="ID")xml.skipCurrentElement();
            else if(n=="Offsets") {QVector<qint64> reverse;while(xml.readNextStartElement()){bool ok;auto v=xml.readElementText().toLongLong(&ok,16);if(ok)reverse.prepend(v);}r.offsets=reverse;}
            else if(n=="Hotkeys") {QString raw;QXmlStreamWriter writer(&raw);writer.writeStartElement(n);int depth=1;while(depth && !xml.atEnd()){auto token=xml.readNext();if(token==QXmlStreamReader::StartElement){writer.writeStartElement(xml.name().toString());writer.writeAttributes(xml.attributes());++depth;}else if(token==QXmlStreamReader::EndElement){writer.writeEndElement();--depth;}else if(token==QXmlStreamReader::Characters)writer.writeCharacters(xml.text().toString());}r.preserved["ctHotkeys"]=raw;}
            else if(n=="Description") r.description=quote(xml.readElementText());
            else if(n=="Address") r.expression=xml.readElementText();
            else if(n=="ShowAsHex") r.value.hex=xml.readElementText()=="1";
            else if(n=="ShowAsSigned") r.value.signedValue=xml.readElementText()=="1";
            else if(n=="GroupHeader") r.group=xml.readElementText()=="1";
            else if(n=="AssemblerScript") {r.script=xml.readElementText();r.scriptKind="aa";}
            else if(n=="VariableType") {auto v=xml.readElementText();for(int i=0;i<=8;++i)if(TypeName(ValueType(i)).compare(v,Qt::CaseInsensitive)==0)r.value.type=ValueType(i);if(v=="Auto Assembler Script")r.scriptKind="aa";}
            else if(n=="Length" || n=="ByteLength") r.value.length=std::clamp(xml.readElementText().toInt(),1,65536);
            else if(n=="Unicode") {if(xml.readElementText()=="1") r.value.type=ValueType::Unicode;}
            else {QString raw;QXmlStreamWriter writer(&raw);writer.writeStartElement(n);writer.writeAttributes(xml.attributes());int depth=1;while(depth && !xml.atEnd()){auto token=xml.readNext();if(token==QXmlStreamReader::StartElement){writer.writeStartElement(xml.name().toString());writer.writeAttributes(xml.attributes());++depth;}else if(token==QXmlStreamReader::EndElement){writer.writeEndElement();--depth;}else if(token==QXmlStreamReader::Characters)writer.writeCharacters(xml.text().toString());}unknown.append(raw);}
        }
        r.preserved["ctUnknown"]=unknown;imported[ownIndex]=r;
    };
    if(!xml.readNextStartElement() || xml.name()!=u"CheatTable"){error="Expected a CheatTable XML document.";return false;}
    while(xml.readNextStartElement()) {if(xml.name()==u"CheatEntries") {while(xml.readNextStartElement()){if(xml.name()==u"CheatEntry")entry({});else xml.skipCurrentElement();}} else if(xml.name()==u"LuaScript") {AddressRecord r;r.id=QUuid::createUuid().toString(QUuid::WithoutBraces);r.description="Table Lua script";r.script=xml.readElementText();r.scriptKind="lua";imported.append(r);}else xml.skipCurrentElement();}
    if(xml.hasError()){error=QString("CT XML line %1: %2").arg(xml.lineNumber()).arg(xml.errorString());return false;}records=std::move(imported);return true;
}
bool Workspace::saveCt(const QString &path, QString &error) const {
    QSaveFile f(path);if(!f.open(QIODevice::WriteOnly)){error=f.errorString();return false;}QXmlStreamWriter x(&f);x.setAutoFormatting(true);x.writeStartDocument();x.writeStartElement("CheatTable");x.writeAttribute("CheatEngineTableVersion","45");x.writeStartElement("CheatEntries");
    auto raw=[&](const QString &text){QXmlStreamReader reader(text);while(!reader.atEnd()){auto t=reader.readNext();if(t==QXmlStreamReader::StartElement){x.writeStartElement(reader.name().toString());x.writeAttributes(reader.attributes());}else if(t==QXmlStreamReader::EndElement)x.writeEndElement();else if(t==QXmlStreamReader::Characters)x.writeCharacters(reader.text().toString());}};
    std::set<QString> written;
    std::function<void(const AddressRecord &)> writeEntry=[&](const AddressRecord &r){if(!written.insert(r.id).second)return;x.writeStartElement("CheatEntry");x.writeTextElement("ID",QString::number(written.size()));x.writeTextElement("Description","\""+r.description+"\"");if(r.group)x.writeTextElement("GroupHeader","1");
        if(r.scriptKind=="aa"){x.writeTextElement("VariableType","Auto Assembler Script");x.writeTextElement("AssemblerScript",r.script);}else {x.writeTextElement("VariableType",TypeName(r.value.type==ValueType::Unicode?ValueType::String:r.value.type));x.writeTextElement("Address",r.expression);x.writeTextElement("ShowAsHex",r.value.hex?"1":"0");x.writeTextElement("ShowAsSigned",r.value.signedValue?"1":"0");if(int(r.value.type)>=6){x.writeTextElement("Length",QString::number(r.value.length));if(r.value.type==ValueType::Unicode)x.writeTextElement("Unicode","1");}if(!r.offsets.isEmpty()){x.writeStartElement("Offsets");for(auto i=r.offsets.crbegin();i!=r.offsets.crend();++i)x.writeTextElement("Offset",QString::number(*i,16));x.writeEndElement();}}
        for(auto u:r.preserved["ctUnknown"].toArray())raw(u.toString());if(r.preserved.contains("ctHotkeys"))raw(r.preserved["ctHotkeys"].toString());
        bool has=false;for(auto &c:records)if(c.parent==r.id && c.scriptKind!="lua"){if(!has){x.writeStartElement("CheatEntries");has=true;}writeEntry(c);}if(has)x.writeEndElement();x.writeEndElement();};
    for(auto &r:records)if(r.parent.isEmpty() && r.scriptKind!="lua")writeEntry(r);for(auto &r:records)if(r.scriptKind!="lua")writeEntry(r);
    x.writeEndElement();QStringList lua;for(auto &r:records)if(r.scriptKind=="lua")lua.append(r.script);if(!lua.isEmpty())x.writeTextElement("LuaScript",lua.join('\n'));x.writeEndElement();x.writeEndDocument();if(x.hasError()||!f.commit()){error=f.errorString();return false;}return true;
}

QVector<PointerPath> ScanPointers(Workspace &w, Address destination, int depth, quint64 maxOffset, std::atomic_bool &cancel, QString &error) {
    error.clear();QVector<PointerPath> result; depth=std::clamp(depth,1,12);if(maxOffset>0x1000000){error="Maximum pointer offset is 0x1000000.";return result;}
    const auto mods=w.service->modules(error);if(!error.isEmpty())return result;
    // 构建一次按值排序的反向索引，而不是重新扫描每个级别的所有页面。
    QVector<QPair<Address,Address>> index;auto regions=w.service->regions(error);const int width=w.service->target().pointerSize;
    constexpr qsizetype maxIndex=8*1024*1024,maxPaths=200000;
    for(auto &r:regions)if(r.readable)for(Address a=r.base;a-r.base<r.size && !cancel;){auto n=std::min<quint64>(1<<20,r.size-(a-r.base));auto b=w.service->read(a,n).bytes;for(int i=(width-a%width)%width;i+width<=b.size();i+=width){auto v=integer(b.mid(i,width));if(v>=0x10000 && v<=0x00007fffffffffffULL){if(index.size()>=maxIndex){error="Pointer index reached its 128 MiB limit; narrow the target memory range.";return {};}index.append({v,a+quint64(i)});}}a+=n;}
    if(cancel){error="Pointer scan cancelled.";return {};}
    std::sort(index.begin(),index.end(),[](auto a,auto b){return a.first<b.first;});
    struct Node{Address value;QVector<qint64> offsets;QVector<Address> visited;};QVector<Node> frontier{{destination,{},{destination}}};
    for(int level=0;level<depth && !cancel && !frontier.isEmpty();++level){QVector<Node> next;
        for(auto &node:frontier){auto begin=std::lower_bound(index.cbegin(),index.cend(),node.value>maxOffset?node.value-maxOffset:0,[](auto p,Address v){return p.first<v;});
            for(auto it=begin;it!=index.cend()&&it->first<=node.value&&!cancel;++it){if(node.visited.contains(it->second))continue;auto offsets=node.offsets;offsets.prepend(qint64(node.value-it->first));bool root=false;
                for(auto &m:mods)if(it->second>=m.base&&it->second-m.base<m.size){result.append({"\""+m.name+"\"+"+QString::number(it->second-m.base,16),offsets});root=true;break;}
                if(!root && level+1<depth){auto visited=node.visited;visited.append(it->second);next.append({it->second,offsets,visited});}if(result.size()+next.size()>maxPaths){error="Pointer search reached 200000 paths; reduce depth or maximum offset.";return {};}
            }
        }frontier=std::move(next);
    }if(cancel){error="Pointer scan cancelled.";return {};}return result;
}
QVector<PointerPath> RescanPointers(Workspace &w,const QVector<PointerPath>&paths,Address destination){QVector<PointerPath> out;for(auto &p:paths){QString e;if(w.resolve(p.root,e,p.offsets)==destination&&e.isEmpty())out.append(p);}return out;}
QJsonArray DescribeStructure(Workspace &w,Address address,int size,QString &error){QJsonArray out;size=std::clamp(size,1,65536);auto b=w.service->read(address,size);if(b.bytes.isEmpty()){error=b.error;return out;}const int pointer=w.service->target().pointerSize;
    for(int i=0;i<b.bytes.size();){auto part=b.bytes.mid(i,pointer);QString type="4 Bytes",display;int take=std::min(4,int(b.bytes.size())-i);
        if(part.size()==pointer){auto v=integer(part);if(v>=0x10000 && w.service->read(v,1).bytes.size()==1){type="Pointer";display="0x"+QString::number(v,16);take=pointer;}}
        if(display.isEmpty()){const auto n=number<float>(b.bytes.mid(i,4));if(std::isfinite(n)&&std::abs(n)>0.0001f&&std::abs(n)<1e8f){type="Float";display=QString::number(n,'g',9);}else display=QString::number(integer(b.bytes.mid(i,take)));}
        out.append(QJsonObject{{"offset",i},{"size",take},{"type",type},{"value",display},{"bytes",QString::fromLatin1(b.bytes.mid(i,take).toHex(' '))}});i+=take;}
    return out;
}
}
