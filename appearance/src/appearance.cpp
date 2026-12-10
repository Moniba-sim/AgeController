#include "simsmod.h"
#include "signatures.h"
#include "head_logic.h"
#include "persist_logic.h"
#include "portrait_logic.h"
#include "birthday_editor.h"
#include "configuration.h"
#include "localization.h"
static_assert(sizeof(void*)==4,"x86 only");
// No CRT import: compiler-generated aggregate copy uses this local byte copy.
extern "C" void* __cdecl memcpy(void* dst,const void* src,size_t n){volatile unsigned char* d=static_cast<volatile unsigned char*>(dst);const volatile unsigned char* s=static_cast<const volatile unsigned char*>(src);for(size_t i=0;i<n;++i)d[i]=s[i];return dst;}

extern "C" void* __cdecl memset(void* dst,int value,size_t n){volatile unsigned char* d=static_cast<volatile unsigned char*>(dst);for(size_t i=0;i<n;++i)d[i]=static_cast<unsigned char>(value);return dst;}

using B=unsigned char*;
static const SimsLoaderApi* api;
static void* regTramp;
static void* dlgEventTramp;
static void* editBeginTramp;
extern "C" void* _ReturnAddress(void);
#pragma intrinsic(_ReturnAddress)
static bool ready,busy,faulted;
static int I(B p,unsigned o){return *reinterpret_cast<int*>(p+o);}
static short S(B p,unsigned o){return *reinterpret_cast<short*>(p+o);}
static B P(B p,unsigned o){return *reinterpret_cast<B*>(p+o);}

template<class T> static T Fn(const OrigSig& s){return reinterpret_cast<T>(api->exeBase+s.rva);}
static B Global(unsigned va){return P(reinterpret_cast<B>(va),0);}
using LookupFn=B (__thiscall*)(B,int);
using CountFn=int (__thiscall*)(B);
using PtrFn=B (__thiscall*)(B);
using BoolFn=bool (__thiscall*)(B);


using CheatFn=bool (__cdecl*)(B,int);
using RegisterFn=void (__thiscall*)(B,const char*,CheatFn,int,const char*);



static B Lookup(const OrigSig& s,B p,int key){return Fn<LookupFn>(s)(p,key);}
struct Context {B sim,house,family,nbhd,module;int familyId,lot;};

static bool ContextNow(Context& c){
    B settings=Global(0x6E486C),app=Global(0x6F2A08);
    if(!settings||!app||app[0x130]||!P(app,0x84))return false;
    c.sim=P(settings,0x1C);c.house=P(settings,0);c.nbhd=P(settings,0x24);
    if(!c.sim||!c.house||!c.nbhd)return false;
    c.module=P(c.house,0x14);c.family=P(c.house,0x10);
    if(!c.module||!c.family||P(c.sim,0xB0)!=c.module)return false;
    c.familyId=I(c.family,0x10C);c.lot=S(c.sim,0x24);
    return c.familyId>0&&c.lot>0&&I(c.family,0x110)==c.lot&&S(c.sim,0x22)==c.familyId&&Fn<BoolFn>(kResidential)(c.sim);
}
// Distinguish the three entry guards rather than presenting a generic cheat error.
static bool Entry(Context& c,const char* command,bool deferred=false){
    bool context=ContextNow(c);B edit=Global(0x6f2630);
    int paused=context?int(S(c.sim,0x32)!=0):-1;
    if(context&&!edit&&(deferred||paused==1))return true;
    B app=Global(0x6f2a08),settings=Global(0x6e486c);
    api->Log("[AppearanceEditor] ENTRY REFUSED command=%s context=%d paused=%d edit=%p app=%p view=%p travel=%d settings=%p deferred=%d",command,context,paused,edit,app,app?P(app,0x84):nullptr,app?int(app[0x130]):-1,settings,deferred);
    return false;
}
static bool Same(const Context& a,const Context& b){return a.sim==b.sim&&a.house==b.house&&a.family==b.family&&a.nbhd==b.nbhd&&a.module==b.module&&a.familyId==b.familyId&&a.lot==b.lot;}
static int Guid(B p){B d=p?P(p,0x11C):nullptr,m=d?P(d,0x60):nullptr;return m?I(m,0x1C):0;}
static int ResourceAge(B resource){
    if(!resource)return 0;
    const char* t=Fn<const char* (__thiscall*)(B,int,int)>(kReadString)(resource,14,-1);
    if(!t)return 0;int n=0;for(int i=0;i<5;i++){char ch=t[i];if(!ch)return n;if(ch<'0'||ch>'9')return 0;n=n*10+ch-'0';}return 0;
}
static int BaseAge(B p){
    B d=p?P(p,0x11C):nullptr,m=d?P(d,0x60):nullptr;
    return m&&S(m,0x12)==2?ResourceAge(P(d,0x88)):0;
}
static unsigned ResourceHash(B p,int entry){
    B d=p?P(p,0x11C):nullptr,m=d?P(d,0x60):nullptr;
    if(!m||S(m,0x12)!=2||!P(d,0x88))return 0;
    const char* t=Fn<const char* (__thiscall*)(B,int,int)>(kReadString)(P(d,0x88),entry,-1);
    if(!t||!*t)return 0;unsigned h=2166136261u;for(int i=0;i<1024;++i){unsigned char ch=static_cast<unsigned char>(t[i]);if(!ch)return h;h=(h^ch)*16777619u;}return 0;
}
static bool InVector(const Context& c,B p){unsigned b=unsigned(I(c.module,0x84)),e=unsigned(I(c.module,0x88));if(!p||!b||e<b||((e-b)&3)||e-b>16384)return false;for(unsigned i=b;i<e;i+=4)if(P(reinterpret_cast<B>(i),0)==p)return true;return false;}
static int RosterCount(const Context& c){return Fn<CountFn>(kCount)(c.family);}
static int Occurrences(const Context& c,int guid){int n=RosterCount(c),found=0;if(n<1||n>64)return 0;for(int i=0;i<n;++i){B m=Lookup(kMember,c.family,i);if(m&&I(m,0)==guid)++found;}return found;}
struct Snapshot {int guid;short neighbor,gender,age,base;};

static bool Identity(const Context& c,const Snapshot& s,B& p,B& r){
    p=Lookup(kPerson,c.module,s.guid);r=Lookup(kRecordGuid,c.nbhd,s.guid);
    return InVector(c,p)&&r&&P(r,8)&&Guid(p)==s.guid&&s.neighbor>0&&S(p,0xF0)>0&&S(p,0x5CA)==s.neighbor&&S(r,0)==s.neighbor&&Lookup(kRecordId,c.nbhd,s.neighbor)==r&&S(p,0x606)==c.familyId&&S(r,0xEE)==c.familyId&&S(p,0x5CC)==0&&S(p,0x60E)==s.gender&&S(r,0xF6)==s.gender&&!(S(p,0x614)&1)&&!(S(r,0xFC)&1)&&S(p,0x63A)==0&&Occurrences(c,s.guid)==1;
}
static B Resource(B p){B d=P(p,0x11C),m=d?P(d,0x60):nullptr;return m&&S(m,0x12)==2?P(d,0x88):nullptr;}
static unsigned Hash(B p,unsigned n){unsigned h=2166136261u;for(unsigned i=0;i<n;++i)h=(h^p[i])*16777619u;return h;}
static void CopyBytes(B out,B in,unsigned n){for(unsigned i=0;i<n;++i)out[i]=in[i];}
static bool SameBytes(B a,B b,unsigned n){for(unsigned i=0;i<n;++i)if(a[i]!=b[i])return false;return true;}
static bool GameText(B s,char* out){unsigned b=unsigned(I(s,0)),e=unsigned(I(s,4)),z=unsigned(I(s,8));return b&&e>b&&z>e&&e-b<head::cap&&head::Copy(out,reinterpret_cast<const char*>(b),e-b);}
static bool BufferText(B s,char* out){unsigned n=static_cast<unsigned short>(S(s,8)),cap=static_cast<unsigned short>(S(s,10));return n&&n<cap&&cap<=256&&head::Copy(out,reinterpret_cast<const char*>(P(s,4)),n);}
static bool ReadSlotText(B slot,head::Pair& p){return slot&&GameText(slot+4,p.suit)&&GameText(slot+0x10,p.skin);}
static bool ReadSlot(B slot,head::Pair& p){return slot&&P(slot,0)&&ReadSlotText(slot,p);}
static bool ReadEntry(B entry,head::Pair& p){return BufferText(entry,p.suit)&&BufferText(entry+0x4c,p.skin);}
struct StackBuffer {unsigned char header[12];char buf[256];};
static_assert(offsetof(StackBuffer,buf)==12,"native stack string layout");
static void InitBuffer(StackBuffer& s){Fn<B (__thiscall*)(B,char*,int,int)>(kStringBuffer)(s.header,s.buf,0,256);*reinterpret_cast<unsigned*>(s.header)=0x666524;}
static __declspec(noinline) bool ReadOriginal(B resource,head::Pair& p){StackBuffer a,b;InitBuffer(a);InitBuffer(b);Fn<void (__thiscall*)(B,int,B,B,bool)>(kParseSuit)(resource,3,a.header,b.header,false);return BufferText(a.header,p.suit)&&BufferText(b.header,p.skin);}
// Borrow the resource only for the native read-only catalog. Never Begin/End an edit.
struct Catalog {
    alignas(4) unsigned char storage[0x98];B vec=nullptr;int count=0;
    explicit Catalog(B resource,int base){
        for(unsigned i=0;i<sizeof(storage);++i)storage[i]=0;
        Fn<PtrFn>(kEditCtor)(storage);
        *reinterpret_cast<B*>(storage+8)=resource;
        int nativeChild=Fn<CountFn>(kCatalogAge)(storage);
        if(head::NativeCatalogStage(base,nativeChild)){count=Fn<CountFn>(kCatalogCount)(storage);vec=P(storage,0x78);}
        api->Log("[AppearanceEditor] CATALOG STAGE base=%d nativeChild=%d count=%d verified=%d",base,nativeChild,count,head::NativeCatalogStage(base,nativeChild));
        *reinterpret_cast<B*>(storage+8)=nullptr;
    }
    ~Catalog(){Fn<void (__thiscall*)(B)>(kEditDtor)(storage);}
    bool Valid() const {return count>=2&&count<=16384&&vec&&head::Vector(unsigned(I(vec,0)),unsigned(I(vec,4)),unsigned(I(vec,8)),0x98,unsigned(count));}
    bool Get(int i,head::Pair& p) const{return i>=0&&i<count&&ReadEntry(P(vec,0)+i*0x98,p);}
};
struct NativeString {
    alignas(4) unsigned char data[12];
    explicit NativeString(const char* s){Fn<B (__thiscall*)(B,const char*)>(kStringCtor)(data,s);}
    ~NativeString(){Fn<void (__thiscall*)(B)>(kStringDtor)(data);}
};
struct Live {Context c;Snapshot s;B person,record,resource,anim,vita,skel,manager,slot,body;short id;};
static __declspec(noinline) bool ReadLive(const Context& c,B p,Live& a){
    if(!InVector(c,p)){api->Log("[AppearanceEditor] LIVE BLOCK no-active-object");return false;}
    int guid=Guid(p);B r=guid?Lookup(kRecordGuid,c.nbhd,guid):nullptr;
    if(!r){api->Log("[AppearanceEditor] LIVE BLOCK no-record");return false;}
    Snapshot s={guid,S(r,0),S(r,0xF6),S(p,0x600),short(BaseAge(p))};B p2,r2;
    if(s.gender<0||s.gender>1||!Identity(c,s,p2,r2)||p2!=p||r2!=r||!head::Eligible(s.age,S(r,0xE8),s.base,g_config.deathAge)||!Fn<BoolFn>(kInWorld)(p)){api->Log("[AppearanceEditor] LIVE BLOCK identity/age/world guid=%08x age=%d record=%d base=%d gender=%d",guid,s.age,S(r,0xe8),s.base,s.gender);return false;}
    B resource=Resource(p),anim=Fn<PtrFn>(kGetAnimator)(p);
    if(!resource||!anim||P(anim,0x138)!=p){api->Log("[AppearanceEditor] LIVE BLOCK animator/resource p=%p animator=%p resource=%p",p,anim,resource);return false;}
    B vita=P(anim,8),slot=P(anim,0x258),manager=Global(0x6f6b64),v=P(anim,0x25c),end=P(anim,0x260);
    if(!vita||!slot||!P(slot,0)||!manager||P(vita,0)!=manager||!P(vita,4)||P(P(slot,0),0)!=P(vita,4)||!v||unsigned(end)<=unsigned(v)||unsigned(end)-unsigned(v)>128||((unsigned(end)-unsigned(v))&3)){api->Log("[AppearanceEditor] LIVE BLOCK skeleton/slot vita=%p slot=%p manager=%p bodyVec=%p end=%p",vita,slot,manager,v,end);return false;}
    B body=P(v,0),ar=P(anim,0x280);
    if(!body||!P(body,0)||P(P(body,0),0)!=P(vita,4)||!ar||ResourceAge(ar)!=s.base){api->Log("[AppearanceEditor] LIVE BLOCK body/animator resource body=%p resource=%p",body,ar);return false;}
    // Native model resource must agree with the cached character resource.
    head::Pair ra,rb;if(!ReadOriginal(resource,ra)||!ReadOriginal(ar,rb)||!head::Equal(ra,rb)){api->Log("[AppearanceEditor] LIVE BLOCK resource head mismatch");return false;}
    a={c,s,p,r,resource,anim,vita,P(vita,4),manager,slot,body,S(p,0xf0)};return true;
}
static bool SameLive(const Live& a,Live& b){Context c;if(!ContextNow(c)||!Same(c,a.c)||!ReadLive(c,Lookup(kPerson,c.module,a.s.guid),b))return false;return a.person==b.person&&a.record==b.record&&a.resource==b.resource&&a.anim==b.anim&&a.vita==b.vita&&a.skel==b.skel&&a.slot==b.slot&&a.body==b.body&&a.id==b.id&&a.s.neighbor==b.s.neighbor&&a.s.age==b.s.age&&a.s.base==b.s.base;}
struct Data {
    unsigned char person[512],recordData[512],motives[132],queue[0x26c];int x,y,level,day,hour,minute;
    unsigned resourceHead,resourceBody;head::Pair body;
    bool Capture(const Live& a){CopyBytes(person,a.person+0x58c,sizeof(person));CopyBytes(recordData,a.record+0x74,sizeof(recordData));CopyBytes(motives,a.person+0x78c,sizeof(motives));CopyBytes(queue,a.person+0x820,sizeof(queue));x=I(a.person,0xf8);y=I(a.person,0xf4);level=I(a.person,0x110);day=S(a.c.sim,0x48);hour=S(a.c.sim,0x10);minute=S(a.c.sim,0x1a);resourceHead=ResourceHash(a.person,3);resourceBody=ResourceHash(a.person,2);return resourceHead&&resourceBody&&ReadSlot(a.body,body);}
    // Diagnostic only: compare the full original snapshot, never rebaseline or write it.
    void PersonDiff(const Live& a,const char* phase) const {
        unsigned changed=0;
        for(unsigned i=0;i<256;++i){
            unsigned before=unsigned(person[2*i])|(unsigned(person[2*i+1])<<8);
            unsigned after=static_cast<unsigned short>(S(a.person,0x58c+2*i));
            if(before!=after){++changed;api->Log("[AppearanceEditor] PERSON DIFF phase=%s guid=%08x index=%u offset=%04x before=%d after=%d raw=%04x/%04x",phase,a.s.guid,i,0x58c+2*i,int(static_cast<short>(before)),int(static_cast<short>(after)),before,after);}
        }
        if(g_config.verbose||changed)api->Log("[AppearanceEditor] PERSON CHECKPOINT phase=%s guid=%08x changed=%u hash=%08x/%08x",phase,a.s.guid,changed,Hash(const_cast<B>(person),sizeof(person)),Hash(a.person+0x58c,sizeof(person)));
    }
    bool Check(const Live& a,bool modalSource=false,bool repairHands=false){head::Pair currentBody;bool pd=SameBytes(person,a.person+0x58c,sizeof(person)),rd=SameBytes(recordData,a.record+0x74,sizeof(recordData)),m=SameBytes(motives,a.person+0x78c,sizeof(motives)),q=SameBytes(queue,a.person+0x820,sizeof(queue)),pos=x==I(a.person,0xf8)&&y==I(a.person,0xf4)&&level==I(a.person,0x110),clock=day==S(a.c.sim,0x48)&&hour==S(a.c.sim,0x10)&&minute==S(a.c.sim,0x1a),res=resourceHead==ResourceHash(a.person,3)&&resourceBody==ResourceHash(a.person,2),bod=(modalSource?ReadSlotText(a.body,currentBody):ReadSlot(a.body,currentBody))&&head::Equal(body,currentBody);
        // Only the two proven native hand selectors may be restored, and only
        // at explicitly authorized modal initialization / removal checkpoints.
        // All other guards are evaluated before touching the active PersonData.
        if(!pd&&repairHands&&rd&&m&&q&&pos&&clock&&res&&bod){
            int mask=head::HandResetMask(person,a.person+0x58c);
            if(mask>0){
                unsigned l=static_cast<unsigned short>(S(a.person,0x5b8)),r=static_cast<unsigned short>(S(a.person,0x5ba));
                if(mask&1)CopyBytes(a.person+0x5b8,person+44,2);
                if(mask&2)CopyBytes(a.person+0x5ba,person+46,2);
                pd=SameBytes(person,a.person+0x58c,sizeof(person));
                api->Log("[AppearanceEditor] HAND RESTORE guid=%08x phase=%s mask=%d left=%u/%d right=%u/%d exact=%d",a.s.guid,modalSource?"initial-bind":"after-removal",mask,l,S(a.person,0x5b8),r,S(a.person,0x5ba),pd);
            }else api->Log("[AppearanceEditor] HAND RESTORE BLOCK guid=%08x reason=unrecognized-person-delta",a.s.guid);
        }
        if(g_config.verbose||!(pd&&rd&&m&&q&&pos&&clock&&res&&bod))api->Log("[AppearanceEditor] INTEGRITY personData=%d recordData=%d motives=%d queueAndCurrent=%d position=%d clock=%d STR=%d body=%d personHash=%08x/%08x activeAge=%d recordAge=%d",pd,rd,m,q,pos,clock,res,bod,Hash(person,sizeof(person)),Hash(a.person+0x58c,sizeof(person)),S(a.person,0x600),S(a.record,0xe8));if(!pd)PersonDiff(a,modalSource?"integrity-modal":"integrity-live");return pd&&rd&&m&&q&&pos&&clock&&res&&bod;
    }
};
static bool HasSuit(B manager,NativeString& suit){return Fn<B (__thiscall*)(B,B)>(kFindSuit)(manager,suit.data)!=nullptr;}
static bool Redress(const Live& a,NativeString& suit,NativeString& skin){return Fn<bool (__thiscall*)(B,B,B,B,B)>(kRedress)(a.slot,a.manager,a.skel,suit.data,skin.data);}
static bool BindingOK(const Live& a,const head::Pair& expected){head::Pair got;return ReadSlot(a.slot,got)&&P(P(a.slot,0),0)==a.skel&&head::Equal(got,expected);}
static __declspec(noinline) bool Execute(bool reset,const head::Pair* chosen=nullptr,B expected=nullptr,bool deferred=false,bool automatic=false){
    Context c;if(!Entry(c,reset?"head_reset":chosen?"wardrobe-commit":"head_next",deferred))return false;
    B selected=automatic&&chosen?expected:Fn<PtrFn>(kSelected)(c.module);Live a;
    if(chosen&&(!expected||selected!=expected)){api->Log("[AppearanceEditor] COMMIT BLOCK - selected person changed");return false;}
    if(!ReadLive(c,selected,a)){api->Log("[AppearanceEditor] REFUSED - selected human, identity, live skeleton, base age or binding not verified");return false;}
    static head::Pair old,target,base;if(!ReadSlot(a.slot,old)||!ReadOriginal(a.resource,base)){api->Log("[AppearanceEditor] REFUSED - unavailable head strings");return false;}
    static Data data;if(!data.Capture(a)){api->Log("[AppearanceEditor] REFUSED - unavailable resource or body");return false;}
    api->Log("[AppearanceEditor] BEFORE guid=%08x neighbor=%d object=%d person=%p anim=%p skeleton=%p age=%d record=%d base=%d suit=%s skin=%s",a.s.guid,a.s.neighbor,a.id,a.person,a.anim,a.skel,a.s.age,S(a.record,0xe8),a.s.base,old.suit,old.skin);
    if(chosen){target=*chosen;if(head::Equal(old,target)){api->Log("[AppearanceEditor] COMMIT NOOP - head unchanged");return true;}}
    else if(reset){target=base;if(head::Equal(old,target)){api->Log("[AppearanceEditor] RESET NOOP - original appearance already active");return true;}}
    else{
        Catalog catalog(a.resource,a.s.base);if(!catalog.Valid()){api->Log("[AppearanceEditor] REFUSED - invalid catalog count=%d",catalog.count);return false;}
        int current=-1;static head::Pair p;
        for(int i=0;i<catalog.count;++i){if(catalog.Get(i,p)&&head::Equal(p,old)){current=i;break;}}
        int next=-1;for(int step=1;step<=catalog.count;++step){int i=head::Next(current,catalog.count,step);if(catalog.Get(i,p)&&!head::Equal(p,old)){target=p;next=i;break;}}
        if(next<0){api->Log("[AppearanceEditor] REFUSED - no alternate head");return false;}
        api->Log("[AppearanceEditor] CATALOG count=%d current=%d next=%d",catalog.count,current,next);
    }
    Live check;if(!SameLive(a,check)||!data.Check(check)||!BindingOK(check,old)){faulted=true;api->Log("[AppearanceEditor] REFUSED - pre-mutation state changed; stop testing");return false;}
    NativeString os(old.suit),ot(old.skin),ns(target.suit),nt(target.skin);
    if(!HasSuit(a.manager,os)||!HasSuit(a.manager,ns)){api->Log("[AppearanceEditor] REFUSED - suit lookup failed; no Redress");return false;}
    api->Log("[AppearanceEditor] REDRESS targetSuit=%s targetSkin=%s reset=%d",target.suit,target.skin,reset);
    bool ret=Redress(a,ns,nt);Live after;bool identity=SameLive(a,after),binding=identity&&BindingOK(after,target);
    if(!ret||!binding){
        api->Log("[AppearanceEditor] REDRESS FAILED native=%d sameInstance=%d binding=%d",ret,identity,binding);
        // If a failed native call removed the head binding, ReadLive cannot pass. Use only a verified original person and unchanged animator/skeleton/slot to recover.
        Context now;bool safe=ContextNow(now)&&Same(c,now)&&InVector(now,a.person)&&Lookup(kPerson,now.module,a.s.guid)==a.person&&Guid(a.person)==a.s.guid&&S(a.person,0xf0)==a.id&&S(a.person,0x5ca)==a.s.neighbor&&Fn<PtrFn>(kGetAnimator)(a.person)==a.anim&&P(a.anim,0x138)==a.person&&P(a.anim,8)==a.vita&&P(a.vita,4)==a.skel&&P(a.anim,0x258)==a.slot&&Global(0x6f6b64)==a.manager;
        bool rollback=safe&&(BindingOK(a,old)||Redress(a,os,ot));if(rollback){Fn<void (__thiscall*)(B)>(kPriorities)(a.skel);a.anim[0xd9]=1;}
        Live restored;bool ok=rollback&&SameLive(a,restored)&&BindingOK(restored,old)&&data.Check(restored);api->Log("[AppearanceEditor] ROLLBACK native=%d verified=%d",rollback,ok);if(!ok)faulted=true;return false;
    }
    Fn<void (__thiscall*)(B)>(kPriorities)(a.skel);a.anim[0xd9]=1;
    bool same=SameLive(a,after);bool stable=same&&BindingOK(after,target)&&data.Check(after);
    api->Log("[AppearanceEditor] AFTER sameInstance=%d verified=%d object=%d person=%p anim=%p skeleton=%p visualOnly=1",same,stable,a.id,a.person,a.anim,a.skel);
    if(!stable){faulted=true;api->Log("[AppearanceEditor] INTEGRITY FAILED - stop testing; exit without saving and restore backup");return false;}
    return true;
}

// Definition-only commit. No EditPerson::Begin/End or character reconstruction.
static const char* STR(B r,int i){return Fn<const char* (__thiscall*)(B,int,int)>(kReadString)(r,i,-1);}
static int STRCount(B r){return Fn<int (__thiscall*)(B,int)>(kSTRCount)(r,-1);}
static bool RawHead(B r,char* out){const char* q=STR(r,3);if(!q)return false;unsigned n=0;while(n<head::cap&&q[n])++n;return head::Copy(out,q,n);}
static unsigned OtherSTR(B r){int n=STRCount(r);if(n<14||n>256)return 0;unsigned h=(2166136261u^unsigned(n))*16777619u;for(int i=1;i<=n;++i){if(i==3)continue;const char* q=STR(r,i);h=(h^unsigned(i))*16777619u;if(!q){h=(h^255u)*16777619u;continue;}int j=0;for(;j<2048&&q[j];++j)h=(h^static_cast<unsigned char>(q[j]))*16777619u;if(j==2048)return 0;h*=16777619u;}return h;}
static void SetHead(B r,const char* raw){Fn<void (__thiscall*)(B,int,const char*)>(kSetSTR)(r,3,raw);}
struct DirtyHead {B nbhd,registry,def,file,resource;int guid,family;short neighbor,gender,chunk,base;char disk[head::cap],target[head::cap];bool used;};
static DirtyHead dirty[64];
static bool Definition(const DirtyHead& d){B settings=Global(0x6e486c);if(!settings||P(settings,0x24)!=d.nbhd||P(settings,0x28)!=d.registry)return false;B def=Lookup(kRegistryDef,d.registry,d.guid);if(!def||def!=d.def||P(def,0)!=d.file||P(def,0x88)!=d.resource)return false;B meta=P(def,0x60),r=Lookup(kRecordGuid,d.nbhd,d.guid);return meta&&S(meta,0x12)==2&&I(meta,0x1c)==d.guid&&S(meta,0x26)==d.chunk&&ResourceAge(d.resource)==d.base&&r&&head::Stage(S(r,0xe8),g_config.deathAge)==head::Stage(d.base,g_config.deathAge)&&Lookup(kRecordId,d.nbhd,d.neighbor)==r&&S(r,0)==d.neighbor&&S(r,0xee)==d.family&&S(r,0xf6)==d.gender&&!(S(r,0xfc)&1);}
struct DiskSTR {
    alignas(4) unsigned char storage[0x6c];
    DiskSTR(){Fn<PtrFn>(kSTRCtor)(storage);}
    ~DiskSTR(){Fn<void (__thiscall*)(B)>(kSTRDtor)(storage);}
    bool Load(const DirtyHead& d){Fn<void (__thiscall*)(B,B,int,unsigned,int,int)>(kSTRBind)(storage,d.file,d.chunk,0x53545223u,0,0);return Fn<int (__thiscall*)(B,int,int)>(kSTRLoad)(storage,0,1)==0;}
};
// Same native resource-get and release path as 46FFA4. The simple STR class
// cannot preserve multiple translations or nonempty comments: fail closed.
static bool DiskShape(const DirtyHead& d,bool inspect=false){
    B vt=P(d.file,0);if(!vt)return false;
    auto get=reinterpret_cast<B (__thiscall*)(B,unsigned,int,void*)>(P(vt,0x38));
    B handle=get(d.file,0x53545223u,d.chunk,reinterpret_cast<void*>(api->exeBase+kSTRDecode.rva));
    if(!handle){api->Log("[AppearanceEditor] HEAD DISK GET FAILED guid=%08x chunk=%d",d.guid,d.chunk);return false;}
    B p=P(handle,0);unsigned n=unsigned(I(handle,4));bool ok=persist::SimpleChunk(p,n);
    auto shape=persist::InspectChunk(p,n);
    if(g_config.verbose||inspect||!ok)api->Log("[AppearanceEditor] HEAD DISK FORMAT format=%04x count=%u parsed=%u textEnd=%u size=%u trailing=%u reason=%s accepted=%d",shape.format,shape.count,shape.parsed,shape.position,n,shape.position<=n?n-shape.position:0,shape.reason,ok);
    if(inspect||!ok){
        auto r=persist::InspectChunk(p,n);
        api->Log("[AppearanceEditor] HEAD DISK DETAIL guid=%08x chunk=%d format=%04x count=%u parsed=%u pos=%u size=%u reason=%s firstLang=%u languageMask=%08x comments=%u firstComment=%u firstLangConflict=%u",d.guid,d.chunk,r.format,r.count,r.parsed,r.position,n,r.reason,r.firstLang,r.languageMask,r.commentCount,r.firstComment,r.firstLangConflict);
        if(p&&n<=65536){const char hex[]="0123456789abcdef";unsigned limit=n<4096?n:4096;
            for(unsigned offset=0;offset<limit;offset+=32){char line[65];unsigned j=0;for(;j<32&&offset+j<limit;++j){unsigned v=p[offset+j];line[j*2]=hex[v>>4];line[j*2+1]=hex[v&15];}line[j*2]=0;api->Log("[AppearanceEditor] HEAD DISK HEX offset=%04x %s",offset,line);}
            api->Log("[AppearanceEditor] HEAD DISK DUMP END bytes=%u complete=%d",limit,limit==n);
        }
    }
    Fn<void (__thiscall*)(B,B)>(kChunkRelease)(d.file,handle);
    if(g_config.verbose||inspect||!ok)api->Log("[AppearanceEditor] HEAD DISK SHAPE guid=%08x size=%u simple=%d",d.guid,n,ok);return ok;
}
static bool DiskRead(const DirtyHead& d,char* raw){if(!Definition(d)||!DiskShape(d))return false;DiskSTR s;return s.Load(d)&&ResourceAge(s.storage)==d.base&&OtherSTR(s.storage)&&RawHead(s.storage,raw);}
static bool SaveHead(DirtyHead& d){
    if(!Definition(d)||!DiskShape(d)){api->Log("[AppearanceEditor] HEAD SAVE BLOCK guid=%08x reason=definition-or-format",d.guid);return false;}
    char memory[head::cap],before[head::cap];if(!RawHead(d.resource,memory)||!persist::Exact(memory,d.target)){api->Log("[AppearanceEditor] HEAD SAVE BLOCK guid=%08x reason=memory-conflict",d.guid);return false;}
    DiskSTR disk;if(!disk.Load(d)||ResourceAge(disk.storage)!=d.base||!RawHead(disk.storage,before)){api->Log("[AppearanceEditor] HEAD SAVE BLOCK guid=%08x reason=disk-age-or-read",d.guid);return false;}
    unsigned other=OtherSTR(disk.storage);if(!other)return false;
    if(persist::Exact(before,d.target)){api->Log("[AppearanceEditor] HEAD SAVE guid=%08x alreadyPresent=1 readback=1",d.guid);return true;}
    if(!persist::Exact(before,d.disk)){api->Log("[AppearanceEditor] HEAD SAVE BLOCK guid=%08x reason=disk-conflict",d.guid);return false;}
    SetHead(disk.storage,d.target);if(!RawHead(disk.storage,before)||!persist::Exact(before,d.target)||OtherSTR(disk.storage)!=other)return false;
    int result=Fn<int (__thiscall*)(B)>(kSTRWrite)(disk.storage);
    DiskSTR check;bool verified=result==0&&DiskShape(d)&&check.Load(d)&&ResourceAge(check.storage)==d.base&&OtherSTR(check.storage)==other&&RawHead(check.storage,before)&&persist::Exact(before,d.target);
    api->Log("[AppearanceEditor] HEAD SAVE guid=%08x result=%d readback=%d otherSTR=%d",d.guid,result,verified,verified);
    return verified;
}
// Save faces (BMP_ 2002) and relationship images (BMP_ 2003). Native full-editor close
// generates mask 0x1f and removes the live object in a separate path. Never call it.
struct BitmapCheck {unsigned size,hash;bool valid;};
static BitmapCheck ReadPortraitBitmap(B file,int chunk){
    BitmapCheck result={};B vt=P(file,0);if(!vt)return result;
    auto get=reinterpret_cast<B (__thiscall*)(B,unsigned,int,void*)>(P(vt,0x38));
    B h=get(file,0x424d505fu,chunk,nullptr);if(!h)return result;
    B p=P(h,0);unsigned n=unsigned(I(h,4));result.size=n;
    if(p&&n>0&&n<=16777216){result.hash=Hash(p,n);result.valid=portrait::NativeBitmap(p,n);}
    Fn<void (__thiscall*)(B,B)>(kChunkRelease)(file,h);return result;
}
static bool SavePortrait(const DirtyHead& d){
    // Fail closed rather than let the renderer create/remove a fallback person.
    Context c;Live a;char raw[head::cap];head::Pair target;
    if(!Definition(d)||!ContextNow(c)||c.nbhd!=d.nbhd||c.familyId!=d.family||Global(0x6f2630)||!ReadLive(c,Lookup(kPerson,c.module,d.guid),a)||a.resource!=d.resource||!RawHead(a.resource,raw)||!persist::Exact(raw,d.target)||!ReadOriginal(a.resource,target)||!BindingOK(a,target)){
        api->Log("[AppearanceEditor] PORTRAIT SAVE DEFER guid=%08x reason=no-safe-live-target",d.guid);return false;
    }
    int idx=Fn<int (__cdecl*)(int)>(kPortraitIndex)(d.guid);
    B entry=idx>=0?Fn<B (__cdecl*)(int)>(kPortraitEntry)(idx):nullptr;
    if(!entry||I(entry,0)!=d.guid||Fn<PtrFn>(kPortraitDef)(entry)!=d.def||P(d.def,0)!=d.file||Fn<B (__cdecl*)(int)>(kPortraitLive)(idx)!=a.person){
        api->Log("[AppearanceEditor] PORTRAIT SAVE DEFER guid=%08x reason=portrait-target-mismatch",d.guid);return false;
    }
    static Data data;if(!data.Capture(a))return false;
    unsigned other=OtherSTR(a.resource);if(!other)return false;
    BitmapCheck before[portrait::variantCount];
    for(unsigned i=0;i<portrait::variantCount;++i)before[i]=ReadPortraitBitmap(d.file,portrait::variants[i].chunk);
    // Full native mask 0x1f uses the verified live target, unlike mask exactly
    // 0x10 (web-only fallback). Render all surfaces without disk writes first.
    // newimage needs a native template surface provider; do not call the
    // renderer with a missing provider and accidentally reuse a stale slot.
    if(!Global(0x6f265c)){api->Log("[AppearanceEditor] PORTRAIT SAVE DEFER guid=%08x reason=no-newimage-provider",d.guid);return false;}
    bool invalid=Fn<bool (__cdecl*)(int)>(kPortraitInvalidate)(d.guid);
    bool rendered=invalid&&Fn<bool (__cdecl*)(int,int,int)>(kPortraitRender)(idx,portrait::renderMask,0);
    Live now;bool intact=SameLive(a,now)&&BindingOK(now,target)&&data.Check(now)&&OtherSTR(a.resource)==other&&RawHead(a.resource,raw)&&persist::Exact(raw,d.target);
    bool entryOK=Fn<B (__cdecl*)(int)>(kPortraitEntry)(idx)==entry&&I(entry,0)==d.guid;
    bool surfaces=entryOK;
    for(const auto& v:portrait::variants){unsigned off=portrait::SlotOffset(v);bool surface=entryOK&&P(entry,off)&&entry[off+4]==0;surfaces=surfaces&&surface;
        if(g_config.verbose||!rendered||!surface||!intact)api->Log("[AppearanceEditor] PORTRAIT RENDER guid=%08x index=%d mask=%d chunk=%d slot=%d native=%d surface=%d sameInstance=%d",d.guid,idx,portrait::renderMask,v.chunk,v.slot,rendered,surface,intact);}
    if(!intact){faulted=true;api->Log("[AppearanceEditor] PORTRAIT INTEGRITY FAILED - restore backup; no BMP write");return false;}
    if(!rendered||!surfaces||!Definition(d)||Fn<PtrFn>(kPortraitDef)(entry)!=d.def)return false;
    bool verified=true;
    for(unsigned i=0;i<portrait::variantCount;++i){const auto& v=portrait::variants[i];unsigned off=portrait::SlotOffset(v);
        if(!Definition(d)||Fn<B (__cdecl*)(int)>(kPortraitEntry)(idx)!=entry||I(entry,0)!=d.guid||Fn<PtrFn>(kPortraitDef)(entry)!=d.def||!P(entry,off)||entry[off+4]!=0){verified=false;break;}
        bool written=Fn<bool (__cdecl*)(B,int,const char*,B)>(kPortraitWrite)(entry,v.chunk,reinterpret_cast<const char*>(v.label),entry+off);
        BitmapCheck after=ReadPortraitBitmap(d.file,v.chunk);
        bool finalIntact=SameLive(a,now)&&BindingOK(now,target)&&data.Check(now)&&OtherSTR(a.resource)==other&&RawHead(a.resource,raw)&&persist::Exact(raw,d.target);
        verified=verified&&written&&after.valid&&finalIntact;
        api->Log("[AppearanceEditor] PORTRAIT SAVE guid=%08x chunk=%d native=%d readback=%d changed=%d bytes=%u/%u hash=%08x/%08x sameInstance=%d",d.guid,v.chunk,written,after.valid,before[i].size!=after.size||before[i].hash!=after.hash,before[i].size,after.size,before[i].hash,after.hash,finalIntact);
        if(!finalIntact){faulted=true;break;}
        if(!verified)break;
    }
    api->Log("[AppearanceEditor] PORTRAIT SAVE COMPLETE guid=%08x allPortraits=%d",d.guid,verified);
    return verified;
}
static bool saving;
void AppearanceAfterSave(void* owner,int result){
    B self=static_cast<B>(owner);
    if(ready&&!saving&&!busy&&!faulted&&result==0){
        saving=true;
        for(auto& d:dirty){
            if(!d.used||d.nbhd!=self)continue;
            if(SaveHead(d)){if(SavePortrait(d))d.used=false;else api->Log("[AppearanceEditor] PORTRAIT SAVE PENDING guid=%08x; head saved",d.guid);}
            else api->Log("[AppearanceEditor] HEAD SAVE FAILED guid=%08x; head persistence not verified",d.guid);
            if(faulted)break;
        }
        saving=false;
    }
}
static void PruneDirty(){B settings=Global(0x6e486c);if(!settings)return;for(auto& d:dirty)if(d.used&&(P(settings,0x24)!=d.nbhd||P(settings,0x28)!=d.registry)){api->Log("[AppearanceEditor] HEAD DIRTY DROP guid=%08x reason=context-changed",d.guid);d.used=false;}}
static __declspec(noinline) bool CommitHead(const Live& a,const head::Pair& target,bool automatic=false){
    static Data data;static head::Pair old;char raw[head::cap],oldRaw[head::cap],animRaw[head::cap],diskRaw[head::cap];
    B ar=P(a.anim,0x280),settings=Global(0x6e486c),def=P(a.person,0x11c),meta=def?P(def,0x60):nullptr;
    if(!settings||!def||!meta||!ar||!persist::Join(target,raw)||!RawHead(a.resource,oldRaw)||!RawHead(ar,animRaw)||!ReadSlot(a.slot,old)||!data.Capture(a)){api->Log("[AppearanceEditor] HEAD COMMIT BLOCK reason=resource-or-snapshot");return false;}
    unsigned other=OtherSTR(a.resource),otherAnim=OtherSTR(ar);if(!other||!otherAnim||a.resource[0x5d]!=0||ar[0x5d]!=0){api->Log("[AppearanceEditor] HEAD COMMIT BLOCK reason=STR-count-or-language count=%d animatorCount=%d language=%d animatorLanguage=%d",STRCount(a.resource),STRCount(ar),a.resource[0x5d],ar[0x5d]);return false;}
    DirtyHead entry={};entry.nbhd=a.c.nbhd;entry.registry=P(settings,0x28);entry.def=def;entry.file=P(def,0);entry.resource=a.resource;entry.guid=a.s.guid;entry.family=a.c.familyId;entry.neighbor=a.s.neighbor;entry.gender=a.s.gender;entry.chunk=S(meta,0x26);entry.base=a.s.base;
    if(!entry.registry||!entry.file||!Definition(entry)||!DiskRead(entry,diskRaw)){api->Log("[AppearanceEditor] HEAD COMMIT BLOCK reason=definition-or-disk-format");return false;}
    DirtyHead* slot=nullptr;DirtyHead* freeSlot=nullptr;for(auto& d:dirty){if(!d.used){if(!freeSlot)freeSlot=&d;}else if(d.nbhd==entry.nbhd&&d.guid==entry.guid){slot=&d;break;}}
    if(slot){if(!Definition(*slot)||!persist::Exact(oldRaw,slot->target)||(!persist::Exact(diskRaw,slot->disk)&&!persist::Exact(diskRaw,slot->target))){api->Log("[AppearanceEditor] HEAD COMMIT BLOCK reason=dirty-conflict");return false;}}
    else{slot=freeSlot;if(!slot||!persist::Exact(diskRaw,oldRaw)){api->Log("[AppearanceEditor] HEAD COMMIT BLOCK reason=disk-memory-conflict-or-capacity");return false;}}
    if(!Execute(false,&target,a.person,true,automatic))return false;
    Live now;if(!SameLive(a,now)||P(now.anim,0x280)!=ar||!data.Check(now)){faulted=true;return false;}
    SetHead(a.resource,raw);if(ar!=a.resource)SetHead(ar,raw);
    char got[head::cap],gotAnim[head::cap];head::Pair parsed;
    bool verified=SameLive(a,now)&&P(now.anim,0x280)==ar&&RawHead(a.resource,got)&&persist::Exact(got,raw)&&RawHead(ar,gotAnim)&&persist::Exact(gotAnim,raw)&&OtherSTR(a.resource)==other&&OtherSTR(ar)==otherAnim&&ReadOriginal(a.resource,parsed)&&head::Equal(parsed,target)&&BindingOK(now,target);
    if(verified){data.resourceHead=ResourceHash(a.person,3);verified=data.resourceHead&&data.Check(now);}
    if(!verified){
        // No blind writes to a changed object or resource.
        Context c;bool safe=ContextNow(c)&&Same(c,a.c)&&Lookup(kPerson,c.module,a.s.guid)==a.person&&InVector(c,a.person)&&Resource(a.person)==a.resource&&Fn<PtrFn>(kGetAnimator)(a.person)==a.anim&&P(a.anim,0x280)==ar;
        if(safe){SetHead(a.resource,oldRaw);if(ar!=a.resource)SetHead(ar,animRaw);}
        bool rollback=safe&&Execute(false,&old,a.person,true,automatic);faulted=true;api->Log("[AppearanceEditor] HEAD STR COMMIT FAILED rollbackVisual=%d; exit without save",rollback);return false;
    }
    // Capture the current disk value, not the last visual preview. Repeated edits
    // replace only the desired head; a normal native save flushes the latest one.
    head::Copy(entry.disk,diskRaw,[] (const char* s){unsigned n=0;while(s[n])++n;return n;}(diskRaw));
    head::Copy(entry.target,raw,[] (const char* s){unsigned n=0;while(s[n])++n;return n;}(raw));
    entry.used=!persist::Exact(entry.disk,entry.target);*slot=entry;
    bool portrait=Fn<bool (__cdecl*)(int)>(kPortraitInvalidate)(a.s.guid);
    bool intact=SameLive(a,now)&&BindingOK(now,target)&&data.Check(now)&&OtherSTR(a.resource)==other&&OtherSTR(ar)==otherAnim;
    api->Log("[AppearanceEditor] HEAD STR COMMIT guid=%08x verified=%d otherSTR=1 pendingSave=%d portraitInvalidated=%d sameInstance=%d",a.s.guid,intact,entry.used,portrait,intact);
    if(!intact){faulted=true;api->Log("[AppearanceEditor] INTEGRITY FAILED after portrait invalidation; exit without saving");return false;}
    return true;
}

// Wardrobe is a real native modal; only its own preview object is ever redressed.
// Suppress the ordinary wardrobe EditPerson::Begin at its verified callsite:
// it can write missing clothing defaults to shared STR#. Native End(false) is a no-op for a fresh editor.
struct WardrobeSession {
    Live live; Data data; Catalog* catalog; B dialog,button,preview,previewAnim,previewSkeleton,previewSlot;
    int previewId,index,steps; bool initializing,beginSkipped,bound,failed,accept;
    head::Pair original,choice; unsigned strHash;
};
static WardrobeSession ws;
struct DeferredHead {
    Live live;head::Pair original,target;unsigned strHash;int phase,frames;bool automatic,applied;
};
static DeferredHead pending;

static unsigned AllSTR(B resource){
    unsigned h=2166136261u;
    for(int i=1;i<=64;++i){const char* q=Fn<const char* (__thiscall*)(B,int,int)>(kReadString)(resource,i,-1);h=(h^unsigned(i))*16777619u;if(!q){h=(h^255u)*16777619u;continue;}int j=0;for(;j<2048&&q[j];++j)h=(h^static_cast<unsigned char>(q[j]))*16777619u;if(j==2048)return 0;h=(h^0u)*16777619u;}
    return h;
}

static bool ObjectTable(B module,B p,int id){
    B begin=P(module,0x18),end=P(module,0x1c);unsigned b=unsigned(begin),e=unsigned(end);
    return id>0&&b&&e>=b&&((e-b)&3)==0&&e-b<=4u*65536&&unsigned(id)<=(e-b)/4&&P(begin,4u*unsigned(id-1))==p;
}
// Checkpoints are scoped to this dialog and validate the source object identity
// without relying on currently attached animator slots or unchanged PersonData.
static void WardrobePersonCheckpoint(const char* phase){
    const Live& a=ws.live;Context c;B p=nullptr,r=nullptr;
    if(!a.person||!ContextNow(c)||!Same(c,a.c)||!ObjectTable(c.module,a.person,a.id)||!Identity(c,a.s,p,r)||p!=a.person||r!=a.record||S(p,0xf0)!=a.id){
        api->Log("[AppearanceEditor] PERSON CHECKPOINT phase=%s skipped=identity",phase);return;
    }
    ws.data.PersonDiff(a,phase);
}
// A native modal can temporarily undress the live renderer. Do not use the
// mutation preflight on that read-only source. Keep all identity/data/resource
// checks, allow only a missing binding (never a binding to a different skeleton).
// After modal removal, the original strict ReadLive/BindingOK is mandatory.
static bool SourceModal(bool repairHands=false){
    const Live& a=ws.live; Context c; B p=nullptr,r=nullptr;
    if(!ContextNow(c)||!Same(c,a.c)||!ObjectTable(c.module,a.person,a.id)||!Identity(c,a.s,p,r)||p!=a.person||r!=a.record||S(p,0xf0)!=a.id||S(p,0x600)!=a.s.age||S(r,0xe8)!=a.s.age||Resource(p)!=a.resource||BaseAge(p)!=a.s.base||!Fn<BoolFn>(kInWorld)(p)){
        api->Log("[AppearanceEditor] WARDROBE SOURCE MODAL BLOCK person/record/context");return false;
    }
    B anim=Fn<PtrFn>(kGetAnimator)(p);
    if(anim!=a.anim||!anim||P(anim,0x138)!=p||P(anim,8)!=a.vita||P(anim,0x258)!=a.slot||Global(0x6f6b64)!=a.manager){api->Log("[AppearanceEditor] WARDROBE SOURCE MODAL BLOCK animator/slot/manager");return false;}
    B v=P(anim,0x25c),end=P(anim,0x260);
    if(!v||unsigned(end)<=unsigned(v)||unsigned(end)-unsigned(v)>128||((unsigned(end)-unsigned(v))&3)||P(v,0)!=a.body){api->Log("[AppearanceEditor] WARDROBE SOURCE MODAL BLOCK body vector");return false;}
    B manager=P(a.vita,0),skel=P(a.vita,4),hb=P(a.slot,0),bb=P(a.body,0);
    B ho=hb?P(hb,0):nullptr,bo=bb?P(bb,0):nullptr;
    bool graph=head::ModalSourceGraph(unsigned(a.skel),unsigned(skel),unsigned(a.manager),unsigned(manager),unsigned(hb),unsigned(ho),unsigned(bb),unsigned(bo));
    if(g_config.verbose||!graph)api->Log("[AppearanceEditor] WARDROBE SOURCE GRAPH expectedSkeleton=%p skeleton=%p expectedManager=%p manager=%p headBinding=%p headOwner=%p bodyBinding=%p bodyOwner=%p accepted=%d",a.skel,skel,a.manager,manager,hb,ho,bb,bo,graph);
    if(!graph)return false;
    // Never call Redress on the live source while the dialog is open.
    head::Pair h; bool paused=S(c.sim,0x32)!=0, text=ReadSlotText(a.slot,h)&&head::Equal(h,ws.original), str=AllSTR(a.resource)==ws.strHash;
    B ar=P(anim,0x280);head::Pair ra,rb;bool resource=ar&&ResourceAge(ar)==a.s.base&&ReadOriginal(a.resource,ra)&&ReadOriginal(ar,rb)&&head::Equal(ra,rb);
    bool data=ws.data.Check(a,true,repairHands&&paused&&text&&str&&resource);
    if(g_config.verbose||!(paused&&data&&text&&str&&resource))api->Log("[AppearanceEditor] WARDROBE SOURCE MODAL sameInstance=1 paused=%d data=%d originalHead=%d STR64=%d animatorResource=%d detachedHead=%d detachedBody=%d",paused,data,text,str,resource,!hb,!bb);
    return paused&&data&&text&&str&&resource;
}
static bool SourceUnchanged(bool repairHands=false){
    if(ws.dialog&&ws.preview)return SourceModal(repairHands);
    Live now;bool same=SameLive(ws.live,now);if(!same){api->Log("[AppearanceEditor] WARDROBE SOURCE BLOCK identity");return false;}
    bool paused=S(now.c.sim,0x32)!=0, binding=BindingOK(now,ws.original), str=AllSTR(now.resource)==ws.strHash;
    bool data=ws.data.Check(now,false,repairHands&&paused&&binding&&str);
    if(g_config.verbose||!(paused&&data&&binding&&str))api->Log("[AppearanceEditor] WARDROBE SOURCE sameInstance=1 paused=%d data=%d originalHead=%d STR64=%d",paused,data,binding,str);return paused&&data&&binding&&str;
}
static bool PreviewOwner(B owner){
    if(!owner||owner==ws.live.person||P(owner,0xdc)!=ws.live.c.module||!(I(owner,0x114)&0x80)||Guid(owner)!=ws.live.s.guid)return false;
    int id=S(owner,0xf0);return id!=ws.live.id&&ObjectTable(ws.live.c.module,owner,id)&&!Fn<BoolFn>(kInWorld)(owner);
}
static bool PreviewLive(B button,Live& a){
    if(!button||I(button,0)!=0x671314||!P(button,0x1ac))return false;
    B owner=P(button,0x1a8);if(!PreviewOwner(owner))return false;
    if(head::Stage(ws.live.s.base)==1){
        int base=BaseAge(owner),age=S(owner,0x600);
        bool child=button[0x223]!=0,adult=button[0x222]!=0;
        bool verified=head::ChildPreview(ws.live.s.base,base,age,child,adult)&&S(owner,0x60e)==ws.live.s.gender;
        if(g_config.verbose||!verified)api->Log("[AppearanceEditor] CHILD PREVIEW STAGE guid=%08x base=%d age=%d childFlag=%d adultFlag=%d verified=%d",ws.live.s.guid,base,age,child,adult,verified);
        if(!verified)return false;
    }
    B anim=Fn<PtrFn>(kGetAnimator)(owner);if(!anim||anim==ws.live.anim||P(anim,0x138)!=owner)return false;
    if(head::Stage(ws.live.s.base)==1&&ResourceAge(P(anim,0x280))!=ws.live.s.base){api->Log("[AppearanceEditor] CHILD PREVIEW BLOCK reason=animator-resource-stage");return false;}
    B vita=P(anim,8),slot=P(anim,0x258),manager=Global(0x6f6b64),v=P(anim,0x25c),end=P(anim,0x260);
    if(!vita||vita==ws.live.vita||!slot||slot==ws.live.slot||!P(slot,0)||manager!=ws.live.manager||P(vita,0)!=manager||!P(vita,4)||P(vita,4)==ws.live.skel||P(P(slot,0),0)!=P(vita,4)||!v||unsigned(end)<=unsigned(v)||unsigned(end)-unsigned(v)>128||((unsigned(end)-unsigned(v))&3))return false;
    B body=P(v,0);if(!body||body==ws.live.body||body==ws.live.slot||slot==ws.live.body||slot==body||!P(body,0)||P(P(body,0),0)!=P(vita,4))return false;
    a=ws.live;a.person=owner;a.anim=anim;a.vita=vita;a.skel=P(vita,4);a.slot=slot;a.body=body;a.id=S(owner,0xf0);return true;
}
static bool PreviewSet(const head::Pair& target,bool initial=false){
    if(!SourceUnchanged(initial))return false;
    Live p;if(!PreviewLive(ws.button,p)||p.person!=ws.preview||p.anim!=ws.previewAnim||p.skel!=ws.previewSkeleton||p.slot!=ws.previewSlot)return false;
    head::Pair old;if(!ReadSlot(p.slot,old))return false;
    if(head::Equal(old,target))return true;
    NativeString ns(target.suit),nt(target.skin),os(old.suit),ot(old.skin);
    if(!HasSuit(p.manager,ns)||!HasSuit(p.manager,os))return false;
    bool ok=Redress(p,ns,nt)&&BindingOK(p,target);
    if(!ok){bool rollback=BindingOK(p,old)||Redress(p,os,ot);api->Log("[AppearanceEditor] PREVIEW ROLLBACK native=%d",rollback);if(rollback){Fn<void (__thiscall*)(B)>(kPriorities)(p.skel);p.anim[0xd9]=1;}return false;}
    Fn<void (__thiscall*)(B)>(kPriorities)(p.skel);p.anim[0xd9]=1;
    // Native preview renderer draws each frame; invalidate the control's cached surface as well.
    reinterpret_cast<void (__thiscall*)(B)>(P(P(ws.button,0),0x168))(ws.button);
    return SourceUnchanged();
}
static bool __fastcall HookEditBegin(B self,void*,B def,B owner){
    using F=bool (__thiscall*)(B,B,B);
    if(ready&&ws.dialog&&ws.initializing&&reinterpret_cast<unsigned>(_ReturnAddress())==0x56d5fc){
        WardrobePersonCheckpoint("preview-edit-begin");
        bool isolated=PreviewOwner(owner)&&P(owner,0x11c)==def&&I(self,0)==0;
        ws.beginSkipped=true;if(!isolated)ws.failed=true;
        if(g_config.verbose||!isolated)api->Log("[AppearanceEditor] PREVIEW EDIT BEGIN SKIPPED isolated=%d owner=%p def=%p",isolated,owner,def);
        return false;
    }
    return reinterpret_cast<F>(editBeginTramp)(self,def,owner);
}
static bool __fastcall HookDlgInit(B self,void*){
    // The vtable slot dispatches here; Seasons may own the native entry.
    auto orig=Fn<BoolFn>(kDlgInit);
    if(!ready||self!=ws.dialog||!ws.catalog)return orig(self);
    if(ws.bound||ws.failed)return orig(self);
    WardrobePersonCheckpoint("before-native-init");
    ws.initializing=true;bool result=orig(self);ws.initializing=false;
    WardrobePersonCheckpoint("after-native-init");
    B title=P(self,0xe0),settings=Global(0x6e486c);
    if(result&&title&&I(title,0)==0x674980&&P(P(title,0),0x9c)==reinterpret_cast<B>(api->exeBase+kTitleSet.rva)){
        const auto& loc=locale::Select(settings?settings[0x64]:0);NativeString label(loc.text[locale::HeadTitle]);
        Fn<void (__thiscall*)(B,B)>(kTitleSet)(title,label.data);char got[head::cap],expected[head::cap];bool verified=GameText(title+0x4c,got)&&GameText(label.data,expected)&&persist::Exact(got,expected);api->Log("[AppearanceEditor] WARDROBE TITLE language=%s verified=%d",loc.tag,verified);
    }else api->Log("[AppearanceEditor] WARDROBE TITLE SKIP - unverified control");
    WardrobePersonCheckpoint("after-title");
    ws.button=P(self,0x134);
    if(!result||ws.failed||!ws.beginSkipped){ws.failed=true;api->Log("[AppearanceEditor] WARDROBE INIT BLOCK native=%d beginSkipped=%d",result,ws.beginSkipped);return result;}
    Live p;
    if(!PreviewLive(ws.button,p)||!P(self,0xe4)||!P(self,0xe8)||!P(self,0xec)||!P(self,0xf0)){ws.failed=true;api->Log("[AppearanceEditor] WARDROBE PREVIEW BLOCK - isolated native preview not verified");return result;}
    ws.preview=p.person;ws.previewId=p.id;ws.previewAnim=p.anim;ws.previewSkeleton=p.skel;ws.previewSlot=p.slot;
    WardrobePersonCheckpoint("before-preview-bind");
    ws.bound=PreviewSet(ws.original,true);if(!ws.bound)ws.failed=true;
    api->Log("[AppearanceEditor] WARDROBE BOUND verified=%d preview=%p previewId=%d live=%p liveId=%d previewSkeleton=%p liveSkeleton=%p",ws.bound,p.person,p.id,ws.live.person,ws.live.id,p.skel,ws.live.skel);
    return result;
}
static int __fastcall HookVitaIndex(B self,void*){
    if(ready&&ws.dialog&&self&&self==P(ws.dialog,0x134))return ws.bound&&!ws.failed?ws.index:-1;
    // Only the two native modal result call sites dispatch here.
    return Fn<CountFn>(kVitaIndex)(self);
}
static bool __fastcall HookDlgEvent(B self,void*,int event,B control){
    using F=bool (__thiscall*)(B,int,B);auto orig=reinterpret_cast<F>(dlgEventTramp);
    if(!ready||self!=ws.dialog||event!=1)return orig(self,event,control);
    if(control&&(control==P(self,0xe4)||control==P(self,0xe8))){
        if(!ws.bound||ws.failed){api->Log("[AppearanceEditor] WARDROBE ARROW BLOCK bound=%d failed=%d",ws.bound,ws.failed);return true;}
        int dir=control==P(self,0xe8)?1:-1;int next=head::WardrobeStep(ws.index,ws.catalog->count,dir);
        head::Pair target;if(next<0||!ws.catalog->Get(next,target)||!PreviewSet(target)){ws.failed=true;api->Log("[AppearanceEditor] WARDROBE STEP BLOCK - no commit; cancel dialog");return true;}
        ws.choice=target;ws.index=next;++ws.steps;if(g_config.verbose)api->Log("[AppearanceEditor] WARDROBE PREVIEW index=%d count=%d suit=%s skin=%s isolated=1",next,ws.catalog->count,target.suit,target.skin);return true;
    }
    if(control&&control==P(self,0xec)){ws.accept=ws.bound&&!ws.failed&&SourceUnchanged();api->Log("[AppearanceEditor] WARDROBE OK accept=%d index=%d",ws.accept,ws.index);}
    else if(control&&control==P(self,0xf0)){ws.accept=false;api->Log("[AppearanceEditor] WARDROBE CANCEL");}
    return orig(self,event,control);
}
static __declspec(noinline) bool Wardrobe(const birthday::Target* automatic=nullptr){
    Context c;if(!Entry(c,"appearance_test"))return false;
    Live a;if(!ReadLive(c,automatic?Lookup(kPerson,c.module,automatic->guid):Fn<PtrFn>(kSelected)(c.module),a))return false;
    if(automatic&&!birthday::Match(*automatic,a.s.guid,a.s.neighbor,a.id,a.s.age,S(a.record,0xe8),a.s.base))return false;
    ws={};ws.live=a;if(!ReadSlot(a.slot,ws.original)||!ws.data.Capture(a))return false;
    ws.strHash=AllSTR(a.resource);if(!ws.strHash)return false;
    Catalog cat(a.resource,a.s.base);if(!cat.Valid())return false;ws.index=-1;
    head::Pair p;for(int i=0;i<cat.count;++i)if(cat.Get(i,p)&&head::Equal(p,ws.original)){ws.index=i;break;}
    if(ws.index<0){api->Log("[AppearanceEditor] WARDROBE REFUSED - current head absent from catalog");return false;}
    ws.choice=ws.original;
    B settings=Global(0x6e486c),app=Global(0x6f2a08),manager=settings?P(settings,0x50):nullptr;
    B root=manager?Fn<PtrFn>(kWindowRoot)(manager):nullptr;
    if(!app||!root||!SourceUnchanged())return false;
    int w=I(root,0x84)-I(root,0x7c),h=I(root,0x88)-I(root,0x80);if(w<300||h<400||w>8192||h>8192)return false;
    B mem=Fn<B (__cdecl*)(unsigned)>(kDlgAlloc)(0x138);if(!mem)return false;
    B dlg=Fn<B (__thiscall*)(B,int,B)>(kDlgCtor)(mem,0,a.person);
    if(!dlg)return false; // native constructor owns its allocation
    int x=I(root,0x7c)+(w-300)/2,y=I(root,0x80)+(h-400)/2;
    ws.catalog=&cat;ws.dialog=dlg;
    WardrobePersonCheckpoint("after-dialog-ctor");
    Fn<void (__thiscall*)(B,int,int,int,int)>(kDlgRect)(dlg,x,y,x+300,y+400);
    api->Log("[AppearanceEditor] WARDROBE OPEN guid=%08x index=%d count=%d object=%d age=%d base=%d stage=%s",a.s.guid,ws.index,cat.count,a.id,a.s.age,a.s.base,head::Stage(a.s.base)==1?"child":"adult");
    WardrobePersonCheckpoint("before-modal");
    int result=Fn<int (__thiscall*)(B,B,bool,int)>(kDlgModal)(app,dlg,true,0);
    WardrobePersonCheckpoint("after-modal");
    // Match the native caller's modal removal path. Preview cleanup is game-owned.
    bool removed=Fn<bool (__thiscall*)(B,B)>(kRemoveWindow)(manager,dlg);
    WardrobePersonCheckpoint("after-preview-removal");
    ws.dialog=nullptr;ws.button=nullptr;ws.catalog=nullptr;
    Context afterContext;bool sameContext=ContextNow(afterContext)&&Same(c,afterContext);
    bool gone=sameContext&&(!ws.preview||!ObjectTable(c.module,ws.preview,ws.previewId));
    bool intact=SourceUnchanged(removed&&gone&&ws.bound&&!ws.failed);bool commit=head::WardrobeCommit(result,ws.accept,ws.bound,ws.failed,removed,gone,intact);
    api->Log("[AppearanceEditor] WARDROBE CLOSE result=%08x explicitOK=%d bound=%d failed=%d removed=%d previewGone=%d sourceIntact=%d steps=%d commit=%d",result,ws.accept,ws.bound,ws.failed,removed,gone,intact,ws.steps,commit);
    if(!intact||!removed||!gone){faulted=true;api->Log("[AppearanceEditor] WARDROBE INTEGRITY FAILED - exit without saving");return false;}
    if(!commit){
        bool canceled=head::WardrobeCancel(result,removed,gone,intact);
        if(canceled){api->Log("[AppearanceEditor] WARDROBE CANCEL COMPLETE previewFailed=%d; no commit",ws.failed);return true;}
        api->Log("[AppearanceEditor] WARDROBE NO COMMIT result=%08x; no live change",result);return false;
    }
    // The modal has closed but the enclosing cheat/UI callback is still on stack.
    // Copy only verified data; do not retain the dialog or catalog pointer.
    pending.live=ws.live;pending.original=ws.original;pending.target=ws.choice;
    pending.strHash=ws.strHash;pending.phase=1;pending.frames=0;pending.automatic=automatic!=nullptr;pending.applied=false;
    api->Log("[AppearanceEditor] WARDROBE COMMIT QUEUED guid=%08x index=%d paused=%d; apply after outer pump",ws.live.s.guid,ws.index,S(c.sim,0x32)!=0);
    return true;
}
// Revalidate after the native pump returns. Same person, same renderer, same
// age/resource; take a fresh data snapshot within Execute so normal simulation
// progress between frames is not mistaken for a mutation. Never force pause/save.
static void DeferredTick(B sim){
    if(!pending.phase||busy||faulted)return;
    Context c;B app=Global(0x6f2a08),view=app?P(app,0x84):nullptr;
    if(!ContextNow(c)||!Same(c,pending.live.c)||c.sim!=sim||Global(0x6f2630)){
        api->Log("[AppearanceEditor] DEFERRED ABORT phase=%d reason=context-or-native-edit",pending.phase);pending.phase=0;return;
    }
    if(!view||view[0x119])return;
    if(pending.phase==1&&++pending.frames<2)return;
    Live now;
    if(!SameLive(pending.live,now)||AllSTR(now.resource)!=pending.strHash){
        api->Log("[AppearanceEditor] DEFERRED ABORT phase=%d reason=identity-renderer-or-STR",pending.phase);pending.phase=0;return;
    }
    if(pending.phase==1){
        if((!pending.automatic&&Fn<PtrFn>(kSelected)(c.module)!=now.person)||(!BindingOK(now,pending.original)&&!BindingOK(now,pending.target))){api->Log("[AppearanceEditor] DEFERRED ABORT reason=selection-or-head-changed");pending.phase=0;return;}
        api->Log("[AppearanceEditor] DEFERRED APPLY guid=%08x paused=%d frames=%d",now.s.guid,S(c.sim,0x32)!=0,pending.frames);
        busy=true;bool applied=CommitHead(now,pending.target,pending.automatic);busy=false;
        pending.applied=applied;if(applied)pending.strHash=AllSTR(now.resource);
        api->Log("[AppearanceEditor] DEFERRED RESULT applied=%d",applied);
        pending.phase=applied?2:0;pending.frames=0;return;
    }
    // Read-only observation after application. Do not retry if the game
    // reloads its STR-defined head; the committed STR head is now authoritative.
    ++pending.frames;bool target=BindingOK(now,pending.target);
    if(!target||pending.frames==1||pending.frames>=30){
        head::Pair current={};ReadSlot(now.slot,current);
        if(g_config.verbose||!target)api->Log("[AppearanceEditor] DEFERRED OBSERVE frame=%d target=%d sameInstance=1 paused=%d suit=%s skin=%s",pending.frames,target,S(c.sim,0x32)!=0,current.suit,current.skin);
    }
    if(!target||pending.frames>=30)pending.phase=0;
}
// Requests originate only in verified native lifecycle events.
// Store context/identity, never a live person pointer across transformation.
static birthday::Queue birthdays;
static Context birthdayContext;
static bool birthdayRunning,birthdayOwnPause;
static birthday::Target birthdayCurrent;
bool AppearanceModalActive(){return busy;}
static void QueueLifecycleEditor(int guid,short neighbor,short object,short age){
    Context c;birthday::Target t={guid,neighbor,object,age};
    if(!ready||faulted||!ContextNow(c)||!birthday::Valid(t)){if(api)api->Log("[AppearanceEditor] BIRTHDAY EDIT SKIP guid=%08x reason=inactive-or-context",guid);return;}
    if((birthdays.count||birthdayRunning)&&!Same(c,birthdayContext)){api->Log("[AppearanceEditor] BIRTHDAY EDIT SKIP guid=%08x reason=batch-context",guid);return;}
    if(birthdayRunning&&birthdayCurrent.guid==guid)return;
    // Native verified child->adult transition supersedes an unflushed child head.
    // Never attempt to apply the former stage's STR or portrait to the new model.
    for(auto& d:dirty)if(d.used&&d.nbhd==c.nbhd&&d.family==c.familyId&&d.guid==guid&&d.neighbor==neighbor&&head::ObsoleteChildEdit(d.base,age)){
        api->Log("[AppearanceEditor] HEAD DIRTY DROP guid=%08x reason=verified-child-to-adult",guid);d.used=false;
    }
    if((age==18&&!g_config.editorAfterGrowingUp)||(age==9&&!g_config.editorAfterCradle)){api->Log("[AppearanceEditor] BIRTHDAY EDIT SKIP guid=%08x reason=config-disabled age=%d",guid,(int)age);return;}
    if(!birthdays.count&&!birthdayRunning)birthdayContext=c;
    int added=birthdays.Push(t);api->Log("[AppearanceEditor] BIRTHDAY EDIT QUEUE guid=%08x neighbor=%d object=%d added=%d count=%u expectedAge=%d",guid,neighbor,object,added,birthdays.count,age);
}
void AppearanceQueueBirthday(int guid,short neighbor,short object){QueueLifecycleEditor(guid,neighbor,object,18);}
void AppearanceQueueNewChild(int guid,short neighbor,short object){QueueLifecycleEditor(guid,neighbor,object,9);}
static void BirthdayFinish(const char* reason){
    Context c;bool same=ContextNow(c)&&Same(c,birthdayContext);
    // Never unpause a different lot, or overwrite a pause owned by the player.
    bool resumed=false;
    if(birthdayOwnPause&&same&&S(c.sim,0x32)!=0&&!faulted){Fn<void (__thiscall*)(B)>(kBirthdayResume)(c.sim);Context after;resumed=ContextNow(after)&&Same(c,after)&&S(after.sim,0x32)==0;}
    api->Log("[AppearanceEditor] BIRTHDAY EDIT END guid=%08x reason=%s context=%d resumed=%d faulted=%d",birthdayCurrent.guid,reason,same,resumed,faulted);
    birthdayRunning=birthdayOwnPause=false;birthdayCurrent={};
    if(!same||faulted)birthdays.Clear();
}
static void BirthdayTick(B sim,bool allowAuto){
    if(busy)return;
    if(birthdayRunning){if(!pending.phase||faulted)BirthdayFinish(faulted?"integrity-fault":pending.applied?"commit-applied":"commit-not-applied");return;}
    if(!birthdays.count)return;
    Context c;
    if(faulted||!ContextNow(c)||!Same(c,birthdayContext)||c.sim!=sim){api->Log("[AppearanceEditor] BIRTHDAY EDIT DROP count=%u reason=context-or-fault",birthdays.count);birthdays.Clear();return;}
    B app=Global(0x6f2a08),view=app?P(app,0x84):nullptr;
    if(!allowAuto||pending.phase||!view||view[0x119]||Global(0x6f2630)||P(app,0x7c)){birthdays.stable=0;return;}
    birthday::Target t=birthdays.entries[0];Live a;
    if(!ReadLive(c,Lookup(kPerson,c.module,t.guid),a)||!birthday::Match(t,a.s.guid,a.s.neighbor,a.id,a.s.age,S(a.record,0xe8),a.s.base)){
        if(birthdays.Expired()){api->Log("[AppearanceEditor] BIRTHDAY EDIT SKIP guid=%08x reason=live-not-ready",t.guid);birthdays.Pop();}return;
    }
    // Require two outer pumps; no GUI modal while native transformation is on stack.
    if(!birthdays.Settled())return;
    birthdays.Pop();birthdayCurrent=t;birthdayRunning=true;
    birthdayOwnPause=S(c.sim,0x32)==0;
    if(birthdayOwnPause)Fn<void (__thiscall*)(B)>(kBirthdayPause)(c.sim);
    Context afterPause;
    if(!ContextNow(afterPause)||!Same(c,afterPause)||S(afterPause.sim,0x32)==0){BirthdayFinish("pause-refused-or-context");return;}
    api->Log("[AppearanceEditor] BIRTHDAY EDIT OPEN guid=%08x neighbor=%d object=%d age=%d base=%d selected=%d ownPause=%d",t.guid,t.neighbor,t.object,a.s.age,a.s.base,Fn<PtrFn>(kSelected)(c.module)==a.person,birthdayOwnPause);
    busy=true;bool result=Wardrobe(&t);busy=false;
    api->Log("[AppearanceEditor] BIRTHDAY EDIT DIALOG guid=%08x success=%d pending=%d",t.guid,result,pending.phase);
    if(!pending.phase||faulted)BirthdayFinish(result?"cancel":"dialog-refused");
}
void AppearanceAfterPump(void* self,bool outer,bool allowAuto,bool allowOpen){
    if(ready&&outer){
        PruneDirty();
        if(pending.phase==1&&pending.automatic&&!allowAuto){api->Log("[AppearanceEditor] BIRTHDAY EDIT COMMIT DROP reason=unsafe-lifecycle");pending.phase=0;}
        DeferredTick(static_cast<B>(self));BirthdayTick(static_cast<B>(self),allowAuto&&allowOpen);
    }
}
static bool CommandReady(B args,int id,const char* name){
    if(!ready||busy||faulted||birthdayRunning||birthdays.count||id!=51||!args||unsigned(I(args,8))-unsigned(I(args,4))!=12){
        if(api)api->Log("[AppearanceEditor] COMMAND BLOCK name=%s ready=%d busy=%d faulted=%d pending=%d id=%d",name,ready,busy,faulted,pending.phase,id);return false;
    }
    // A new explicit action supersedes a pending choice, preventing stale writes.
    if(pending.phase==1)api->Log("[AppearanceEditor] DEFERRED CANCELED reason=new-command command=%s",name);
    pending.phase=0;return true;
}
// Explicit read-only resource inspection. No SetHead, Redress, Save or editor session.
static bool __cdecl InspectHead(B args,int id){
    if(!CommandReady(args,id,"head_inspect"))return false;
    Context c;Live a;if(!Entry(c,"head_inspect")||!ReadLive(c,Fn<PtrFn>(kSelected)(c.module),a))return false;
    B settings=Global(0x6e486c),def=P(a.person,0x11c),meta=def?P(def,0x60):nullptr;
    if(!settings||!def||!meta)return false;
    DirtyHead d={};d.nbhd=c.nbhd;d.registry=P(settings,0x28);d.def=def;d.file=P(def,0);d.resource=a.resource;d.guid=a.s.guid;d.family=c.familyId;d.neighbor=a.s.neighbor;d.gender=a.s.gender;d.chunk=S(meta,0x26);d.base=a.s.base;
    if(!d.registry||!d.file||!Definition(d)){api->Log("[AppearanceEditor] HEAD INSPECT BLOCK definition");return false;}
    char raw[head::cap];bool got=RawHead(a.resource,raw);
    api->Log("[AppearanceEditor] HEAD INSPECT guid=%08x neighbor=%d chunk=%d active=%d record=%d base=%d nativeCount=%d nativeLanguage=%d rawHead=%s",d.guid,d.neighbor,d.chunk,a.s.age,S(a.record,0xe8),a.s.base,STRCount(a.resource),a.resource[0x5d],got?raw:"unavailable");
    bool simple=DiskShape(d,true);api->Log("[AppearanceEditor] HEAD INSPECT COMPLETE simple=%d; no mutation",simple);return true;
}
// Repair a previously saved head without selecting another head. No disk write
// is done by the cheat; queue the current definition for the next native save.
static bool __cdecl QueuePortrait(B args,int id){
    if(!CommandReady(args,id,"head_portrait"))return false;
    Context c;Live a;if(!Entry(c,"head_portrait")||!ReadLive(c,Fn<PtrFn>(kSelected)(c.module),a))return false;
    B settings=Global(0x6e486c),def=P(a.person,0x11c),meta=def?P(def,0x60):nullptr;
    head::Pair target;if(!settings||!def||!meta||!ReadOriginal(a.resource,target)||!BindingOK(a,target))return false;
    DirtyHead d={};d.nbhd=c.nbhd;d.registry=P(settings,0x28);d.def=def;d.file=P(def,0);d.resource=a.resource;d.guid=a.s.guid;d.family=c.familyId;d.neighbor=a.s.neighbor;d.gender=a.s.gender;d.chunk=S(meta,0x26);d.base=a.s.base;
    if(!d.registry||!d.file||!Definition(d)||!RawHead(d.resource,d.target)||!DiskRead(d,d.disk)||!persist::Exact(d.disk,d.target)){
        api->Log("[AppearanceEditor] PORTRAIT QUEUE BLOCK guid=%08x reason=not-already-saved",d.guid);return false;
    }
    DirtyHead* slot=nullptr;for(auto& x:dirty){if(x.used&&x.nbhd==d.nbhd&&x.guid==d.guid){slot=&x;break;}if(!x.used&&!slot)slot=&x;}
    if(!slot)return false;
    d.used=true;*slot=d;api->Log("[AppearanceEditor] PORTRAIT QUEUED guid=%08x chunks=2002-2007; next native save; no mutation",d.guid);return true;
}
static bool __cdecl OpenWardrobe(B args,int id){if(!CommandReady(args,id,"appearance_test"))return false;busy=true;bool result=Wardrobe();busy=false;return result;}
static bool Run(B args,int id,bool reset){if(!CommandReady(args,id,reset?"head_reset":"head_next"))return false;busy=true;bool result=Execute(reset);busy=false;return result;}
static bool __cdecl Next(B args,int id){return Run(args,id,false);}
static bool __cdecl Reset(B args,int id){return Run(args,id,true);}
static void __fastcall HookRegister(B self,void*,const char* command,CheatFn cb,int id,const char* help){
    auto reg=reinterpret_cast<RegisterFn>(regTramp);reg(self,command,cb,id,help);
    if(ready&&self&&id==51&&cb==Fn<CheatFn>(kNativeCheat)&&head::Eq(command,"edit_char")){
        unsigned char flag=self[0x48];self[0x48]=0;
        reg(self,"head_next",&Next,51,"head_next - preview next head, select child or adult at home and pause");
        reg(self,"head_reset",&Reset,51,"head_reset - restore current STR head visually");
        reg(self,"appearance_test",&OpenWardrobe,51,"appearance_test - head selection wardrobe preview");
        reg(self,"head_inspect",&InspectHead,51,"head_inspect - read-only STR resource diagnostics");
        reg(self,"head_portrait",&QueuePortrait,51,"head_portrait - queue repair of all saved portrait variants for next native save");self[0x48]=flag;
        api->Log("[AppearanceEditor] COMMAND REGISTER appearance_test/head_next/head_reset/head_inspect/head_portrait; native cheat policy restored=%d",self[0x48]==flag);
    }
}
// Keep Seasons' entry detours untouched. These are native CC call sites and
// one vtable pointer, all verified before installation. If any patch fails,
// ready stays false and installed wrappers forward to the native entry.
static bool PatchIndexCall(unsigned va){
    B site=reinterpret_cast<B>(va);
    unsigned expected=0x56d9a6u-(va+5u);
    if(site[0]!=0xe8||static_cast<unsigned>(I(site,1))!=expected)return false;
    unsigned char patch[5]={0xe8,0,0,0,0};
    unsigned rel=reinterpret_cast<unsigned>(&HookVitaIndex)-(va+5u);
    memcpy(patch+1,&rel,4);
    return api->WriteCode(site,patch,5)&&site[0]==0xe8&&static_cast<unsigned>(I(site,1))==rel;
}
static bool InstallWardrobeDispatch(){
    B slot=reinterpret_cast<B>(0x66a9ec);
    if(P(slot,0)!=reinterpret_cast<B>(api->exeBase+kDlgInit.rva))return false;
    void* replacement=reinterpret_cast<void*>(&HookDlgInit);
    if(!api->WriteCode(slot,&replacement,4)||P(slot,0)!=reinterpret_cast<B>(replacement))return false;
    if(!PatchIndexCall(0x509911)||!PatchIndexCall(0x50992f))return false;
    api->Log("[AppearanceEditor] COMPAT DISPATCH READY vtable=0066a9ec ok=00509911 cancel=0050992f; native entry points preserved");
    return true;
}
int AppearancePreflight(const SimsLoaderApi* a){
    if(!a||a->size<offsetof(SimsLoaderApi,gameBuild)+sizeof(unsigned)||a->version!=1||SimsMod_GetGame(a)!=SIMSMOD_GAME_COMPLETE||a->exeBase!=0x400000||!a->Log||!a->SigCheck||!a->Detour||!a->WriteCode)return 1;
    api=a;api->Log("[AppearanceEditor] v1.0 Release core; CC 2003; preflight before native patches");
    for(auto s:kAll){char why[128];if(!api->SigCheck(s,why,sizeof(why))){api->Log("[AppearanceEditor] SIGNATURE FAIL VA=%08x %s",a->exeBase+s->rva,why);return 2;}if(g_config.verbose)api->Log("[AppearanceEditor] SIGNATURE OK VA=%08x",a->exeBase+s->rva);}
    return 0;
}
int AppearanceInstall(){
    if(!api)return 1;
    if(!api->Detour("AppearanceEditor.CheatRegister",&kRegister,reinterpret_cast<void*>(&HookRegister),&regTramp)){api->Log("[AppearanceEditor] HOOK FAILED; inactive");return 3;}
    struct Hook {const char* name;const OrigSig* sig;void* target;void** tramp;};
    const Hook hooks[]={ {"Wardrobe.Event",&kDlgEvent,reinterpret_cast<void*>(&HookDlgEvent),&dlgEventTramp}, {"Wardrobe.EditBegin",&kEditBegin,reinterpret_cast<void*>(&HookEditBegin),&editBeginTramp} };
    for(const auto& hook:hooks){if(!api->Detour(hook.name,hook.sig,hook.target,hook.tramp)){api->Log("[AppearanceEditor] HOOK FAILED %s; inactive",hook.name);return 3;}}
    if(!InstallWardrobeDispatch()){api->Log("[AppearanceEditor] COMPAT DISPATCH FAILED; inactive, installed wrappers forward");return 3;}
    ready=true;api->Log("[AppearanceEditor] SHARED HOOKS READY - pump/save owned by AgeController");api->Log("[AppearanceEditor] READY - appearance_test / head_next / head_reset / head_inspect / head_portrait; human age 8-%d at home on pause; wardrobe preview; deferred STR commit; native-save STR and all six BMP flush; no forced saves",g_config.deathAge-1);return 0;
}
