// AgeController v1.0 - startup-only configuration, fixed 18:00 aging.
// Native multi-tick gosub, no forced saves or external files.
#include "simsmod.h"
#include "travel_guard.h"
#include "persistent_travel.h"
#include "return_guard.h"
#include "lifecycle_guard.h"
#include "aging_clock.h"
#include "baby_guard.h"
#include "cake_guard.h"
#include "diagnostic_guard.h"
#include "configuration.h"
#include "localization.h"
static_assert(sizeof(void*) == 4, "Build x86");
// Separate translation units, one DLL, single owners of shared hooks.
int AppearancePreflight(const SimsLoaderApi*);
int AppearanceInstall();
void AppearanceAfterSave(void*,int);
void AppearanceAfterPump(void*,bool,bool,bool);
void AppearanceQueueBirthday(int,short,short);
void AppearanceQueueNewChild(int,short,short);
bool AppearanceModalActive();
extern "C" __declspec(dllexport) const unsigned SimsMod_Games = SIMSMOD_GAME_COMPLETE;

static const OrigSig kTransition = {0x0002DB93u,16,
 {0xB8,0x60,0xC8,0x64,0x00,0xE8,0x87,0x70,0x20,0x00,0x83,0xEC,0x34,0xA1,0x6C,0x48},0};
static const OrigSig kQueue = {0x0006DD08u,16,
 {0x53,0x8B,0xD9,0x56,0x8B,0x83,0xA4,0x01,0x00,0x00,0x8B,0x30,0x3B,0xF0,0x74,0x74},0};
static const OrigSig kStringSetter = {0x001876ACu,16,
 {0x56,0x8B,0xF1,0x6A,0xFF,0x8B,0xCE,0xE8,0x2D,0x85,0xEE,0xFF,0x39,0x44,0x24,0x08},0};
static const OrigSig kAgeWriteSite = {0x0000CCA6u,10,
 {0x50,0x6A,0x0E,0x8B,0xCF,0xE8,0xFC,0xA9,0x17,0x00},0};
static const SimsLoaderApi* g_api;
// 0x46DD60 caller: ECX=neighborhood, push output ID*, push input ID*.
// 0x42DE9E ret 8; caller tests AL. Input ID may be zeroed by original.
typedef bool (__thiscall *TransitionFn)(void*, short*, short*);
static void* g_trampoline;
static unsigned g_sequence;
static void* g_stringTrampoline;
static unsigned g_activeSequence;
static unsigned g_sourceHits;
static const char kNewAge[] = "18";
extern "C" void* _ReturnAddress(void);
#pragma intrinsic(_ReturnAddress)
// Native setter: ECX=string resource, stack index and C string, ret 8.
// Preserve EAX even though the verified caller ignores it.
typedef unsigned (__thiscall *StringSetterFn)(void*, int, const char*);
static unsigned __fastcall HookStringSetter(void* self, void*, int index, const char* text)
{
    const void* caller = _ReturnAddress();
    if (g_activeSequence && self && index==14 &&
        caller==reinterpret_cast<void*>(g_api->exeBase+0xCCA6+10) &&
        text==reinterpret_cast<const char*>(g_api->exeBase+0x2C103C)) {
        ++g_sourceHits;
        g_api->Log("[AgeController] #%u SOURCE: native age string[14] 27 -> 18; resource=%p",g_activeSequence,self);
        text=kNewAge;
    }
    return reinterpret_cast<StringSetterFn>(g_stringTrampoline)(self,index,text);
}

// Same current-house/person-vector lookup as 0x42DBA0..0x42DBDE.
// Re-read vector after original call; never retain an old Sim pointer.
static const unsigned char* FindPerson(short id)
{
    if (id <= 0) return 0;
    const unsigned char* settings = *reinterpret_cast<unsigned char* const*>(g_api->exeBase + 0x2E486C);
    if (!settings) return 0;
    const unsigned char* house = *reinterpret_cast<unsigned char* const*>(settings);
    if (!house) return 0;
    const unsigned char* module = *reinterpret_cast<unsigned char* const*>(house + 0x14);
    if (!module) return 0;
    typedef const unsigned char* Person;
    Person const* begin = *reinterpret_cast<Person const* const*>(module + 0x84);
    Person const* end = *reinterpret_cast<Person const* const*>(module + 0x88);
    unsigned b = reinterpret_cast<unsigned>(begin), e = reinterpret_cast<unsigned>(end);
    if (!b || e < b || ((e-b)&3u) || e-b > 4096u*4u) return 0;
    for (unsigned i=0;i<(e-b)/4u;++i) {
        Person p=begin[i];
        if (p && *reinterpret_cast<const short*>(p+0xF0)==id) return p;
    }
    return 0;
}
struct SimSnapshot { short neighbor, age, family; };
static bool Snapshot(unsigned seq,const char* stage,short id,SimSnapshot* out)
{
    const unsigned char* p=FindPerson(id);
    if (!p) {
        g_api->Log("[AgeController] #%u %s: ObjectID=%d NOT FOUND",seq,stage,(int)id);
        return false;
    }
    short neighbor=*reinterpret_cast<const short*>(p+0x5CA);
    short age=*reinterpret_cast<const short*>(p+0x600);
    short family=*reinterpret_cast<const short*>(p+0x606);
    if (out) { out->neighbor=neighbor; out->age=age; out->family=family; }
    g_api->Log("[AgeController] #%u %s: ObjectID=%d NeighborID=%d PersonAge=%d Family=%d ptr=%p",seq,stage,(int)id,(int)neighbor,(int)age,(int)family,p);
    return true;
}
static bool BeginTransitionGuard(short id,unsigned seq);
static void EndTransitionGuard(bool armed);
// x86 fastcall adapter: ECX=this, EDX unused, 2 stack args; callee pops 8.
static bool __fastcall HookTransition(void* self,void*,short* input,short* output)
{
    unsigned seq=++g_sequence;
    short id=input?*input:0;
    SimSnapshot before={}, after={};
    g_api->Log("[AgeController] #%u ENTER ChildToAdult candidate inputID=%d",seq,(int)id);
    bool pre=Snapshot(seq,"PRE",id,&before);
    bool lifeArmed=BeginTransitionGuard(id,seq);
    // Only arm the native setter while handling a verified child. Restore prior
    // scope even if a nested transition is called; game transition runs synchronously.
    unsigned previousSequence=g_activeSequence, previousHits=g_sourceHits;
    g_activeSequence=(pre && before.neighbor>0 && before.family>0 && before.age>0 && before.age<18)?seq:0;
    g_sourceHits=0;
    bool result=reinterpret_cast<TransitionFn>(g_trampoline)(self,input,output);
    unsigned hits=g_sourceHits;
    g_activeSequence=previousSequence;
    g_sourceHits=previousHits;
    EndTransitionGuard(lifeArmed);
    short out=(result && output)?*output:0;
    g_api->Log("[AgeController] #%u RETURN success=%d inputID_after=%d outputID=%d sourceHits=%u",seq,(int)result,input?(int)*input:0,(int)out,hits);
    if (result && output && Snapshot(seq,"POST",out,&after)) {
        bool same=pre && before.neighbor==after.neighbor && before.family==after.family;
        g_api->Log("[AgeController] #%u RESULT identity=%d age=%d sourceHits=%u; no direct PersonData write",seq,(int)same,(int)after.age,hits);
    }
    return result;
}
// 0x46D461: native simulation step, no stack args, result in AL.
// It increments [this+0x48] at midnight (0x46D505), not via SetGlobal.
static const OrigSig kClock={0x6D461,16,{0x55,0x8B,0xEC,0x83,0xEC,0x28,0x53,0x56,0x57,0x8B,0xD9,0xE8,0xD5,0x20,0x00,0x00},0};
static const OrigSig kCount={0x102E1,16,{0x8B,0x81,0x30,0x01,0,0,0x81,0xC1,0x2C,0x01,0,0,0x2B,0x01,0xC1,0xF8},0};
static const OrigSig kMember={0x102AB,16,{0x8B,0x54,0x24,0x04,0x85,0xD2,0x7C,0x1C,0x8D,0x81,0x2C,0x01,0,0,0x8B,0x89},0};
static const OrigSig kPersonByGuid={0x4097D,16,{0x55,0x8B,0xEC,0x83,0xEC,0x10,0x89,0x4D,0xF0,0x8B,0x45,0xF0,0x8B,0x80,0x84,0},0};
static const OrigSig kNeighborByGuid={0x25769,16,{0x55,0x8B,0xEC,0x51,0x83,0x7D,0x08,0,0x75,0x04,0x33,0xC0,0xEB,0x3F,0x83,0x65},0};
static const OrigSig kNeighborById={0x2573E,16,{0x8B,0x54,0x24,0x04,0x83,0xFA,0x01,0x7C,0x1D,0x8D,0x81,0x48,0x01,0x00,0x00,0x8B},0};
static const OrigSig kResidential={0x74BC,16,{0x66,0x8B,0x41,0x24,0x8B,0x0D,0x6C,0x48,0x6E,0,0x0F,0xBF,0xC0,0x8B,0x49,0x24},0};
static const OrigSig kEnqueue={0x6DC56,16,{0x8B,0x44,0x24,0x04,0x81,0xC1,0xA4,0x01,0x00,0x00,0x50,0x83,0x60,0x0C,0x00,0x66},0};
static const OrigSig kPoll={0x6DC72,16,{0x55,0x8B,0xEC,0x8D,0x91,0xA4,0x01,0x00,0x00,0x56,0x57,0x8B,0x0A,0x8B,0x01,0x3B},0};
static void* g_clockTrampoline;
static void* g_queueTrampoline;
static bool g_autoReady;
typedef bool (__thiscall *ClockFn)(void*);
typedef const unsigned char* Bytes;
static short S(Bytes p,unsigned off) {return *reinterpret_cast<const short*>(p+off);}
static int I(Bytes p,unsigned off) {return *reinterpret_cast<const int*>(p+off);}
static Bytes P(Bytes p,unsigned off) {return *reinterpret_cast<Bytes const*>(p+off);}
struct ClockContext {Bytes sim,house,family,nbhd,module; int familyId,home,lot,globalFamily;};
static ClockContext g_last={};
static bool g_seen=false;
static int g_lastDay,g_lastHour,g_lastMinute;
static int g_lastAgedDay=-1;
static bool ReadContext(Bytes sim,ClockContext& c) {
    Bytes settings=P(reinterpret_cast<Bytes>(g_api->exeBase+0x2E486C),0);
    if (!settings || P(settings,0x1C)!=sim) return false;
    c.sim=sim; c.house=P(settings,0); c.nbhd=P(settings,0x24);
    if (!c.house || !c.nbhd) return false;
    c.module=P(c.house,0x14); c.family=P(c.house,0x10);
    if (!c.module || !c.family || P(sim,0xB0)!=c.module) return false;
    c.familyId=I(c.family,0x10C); c.home=I(c.family,0x110);
    c.lot=S(sim,0x24); c.globalFamily=S(sim,0x22);
    return c.familyId>0 && c.lot>0;
}
static bool SameContext(const volatile ClockContext& a,const volatile ClockContext& b) {
    return a.sim==b.sim && a.house==b.house && a.family==b.family && a.nbhd==b.nbhd && a.module==b.module && a.familyId==b.familyId && a.home==b.home && a.lot==b.lot && a.globalFamily==b.globalFamily;
}
// Queue node payload as copied by 0x46DE2B..0x46DE34 (5 dwords).
// Dispatcher 0x451350..0x451388 writes requester, target and operation 0.
struct NativeRequest { short requester,target,output,reserved; int operation,status; short ttl,padding; };
static_assert(sizeof(NativeRequest)==20 && offsetof(NativeRequest,operation)==8 && offsetof(NativeRequest,status)==12 && offsetof(NativeRequest,ttl)==16,"Native request layout");
struct PendingChild {int guid; short neighbor; int waitHour; bool cake;};
static bool g_cakeReady;
static void ClearCakeEvents(const char* reason);
static void ClearDiagnostics(const char* reason);
static bool CakeSkipDaily(const ClockContext&,Bytes,Bytes,int,short);
static bool CakePending(const ClockContext&,int,short);
static PendingChild g_pending[64];
static int g_pendingCount;
static ClockContext g_pendingContext;

static bool g_inQueue;
static void ClearPending(const char* reason) {
    if(g_pendingCount) g_api->Log("[AgeController] BIRTHDAY CANCEL pending=%d reason=%s",g_pendingCount,reason);
    g_pendingCount=0;
}
static void ScheduleChild(const ClockContext& c,int guid,short neighbor,bool fromCake=false) {
    if(!g_config.enabled)return;
    if(!g_autoReady) {g_api->Log("[AgeController] AGE HOLD guid=%08x age=17 reason=auto-unavailable",guid);return;}
    if(!g_pendingCount) g_pendingContext=c;
    if(!SameContext(c,g_pendingContext)) return;
    for(int k=0;k<g_pendingCount;++k) if(g_pending[k].guid==guid) {if(g_pending[k].neighbor==neighbor&&fromCake)g_pending[k].cake=true;return;}
    if(g_pendingCount>=64) return;
    g_pending[g_pendingCount].guid=guid;g_pending[g_pendingCount].neighbor=neighbor;g_pending[g_pendingCount].waitHour=-1;g_pending[g_pendingCount].cake=fromCake;++g_pendingCount;
    g_api->Log("[AgeController] BIRTHDAY SCHEDULE guid=%08x NeighborID=%d day=%d age=17 source=%s",guid,(int)neighbor,(int)S(c.sim,0x48),fromCake?"cake":"clock");
}
config::Settings g_config=config::Defaults();
static bool g_deathArmed;
// One read-only Win32 API, absolute path supplied by loader. No CRT.
extern "C" __declspec(dllimport) unsigned long __stdcall GetPrivateProfileStringA(const char*,const char*,const char*,char*,unsigned long,const char*);
static int ReadSetting(const char* path,const char* section,const char* key,int fallback,int lo,int hi){
    char value[64];unsigned long n=GetPrivateProfileStringA(section,key,"",value,sizeof(value),path);
    int parsed=n<sizeof(value)-1?config::Parse(value,-1,lo,hi):-1;
    if(parsed<0){if(n)g_api->Log("[AgeController] CONFIG INVALID [%s] %s; default=%d",section,key,fallback);return fallback;}
    return parsed;
}
static void LoadConfig(){
    char path[1024];const char* dir=g_api->exeDir;int n=0;
    if(dir)while(dir[n]&&n<980){path[n]=dir[n];++n;}
    if(dir&&n>0&&n<980){
        const char* tail="\\mods\\AgeController.ini";while(*tail)path[n++]=*tail++;path[n]=0;
        g_config.enabled=ReadSetting(path,"Aging","Enabled",1,0,1)!=0;
        g_config.deathAge=ReadSetting(path,"Aging","DeathAge",75,config::MinDeathAge,config::MaxDeathAge);
        g_config.protectLastHuman=ReadSetting(path,"Aging","ProtectLastHuman",1,0,1)!=0;
        g_config.editorAfterGrowingUp=ReadSetting(path,"Appearance","EditorAfterGrowingUp",1,0,1)!=0;
        g_config.editorAfterCradle=ReadSetting(path,"Appearance","EditorAfterCradle",1,0,1)!=0;
        g_config.birthday=ReadSetting(path,"Notifications","Birthday",1,0,1)!=0;
        g_config.oldAge=ReadSetting(path,"Notifications","OldAge",1,0,1)!=0;
        g_config.verbose=ReadSetting(path,"Diagnostics","VerboseLogging",0,0,1)!=0;
        g_api->Log("[AgeController] CONFIG path=%s",path);
    }else g_api->Log("[AgeController] CONFIG no valid exeDir; defaults");
    g_api->Log("[AgeController] CONFIG effective Enabled=%d DeathAge=%d ProtectLastHuman=%d EditorAfterGrowingUp=%d EditorAfterCradle=%d Birthday=%d OldAge=%d VerboseLogging=%d AgingHour=18 AgeIncrement=1",(int)g_config.enabled,g_config.deathAge,(int)g_config.protectLastHuman,(int)g_config.editorAfterGrowingUp,(int)g_config.editorAfterCradle,(int)g_config.birthday,(int)g_config.oldAge,(int)g_config.verbose);
}
static int GameMinute(Bytes sim);
static bool g_autoDeathReady;
static int g_autoDispatchGuid;
struct PendingDeath { int guid; short neighbor, age; int waitHour, retryAt; };
static PendingDeath g_old[64];
static int g_oldCount;
static int g_lastDiscovery=-1;
static ClockContext g_oldContext;
static void ClearOld(const char* reason) {
 if(g_oldCount) g_api->Log("[AgeController] AUTO DEATH CANCEL count=%d reason=%s",g_oldCount,reason);
 g_oldCount=0;
}
static void ScheduleOld(const ClockContext& c,int guid,short neighbor,short age) {
 if(!g_config.enabled)return;
 if(!g_autoDeathReady) {g_api->Log("[AgeController] AUTO DEATH HOLD guid=%08x age=%d reason=unavailable",guid,(int)age);return;}
 if(!g_oldCount) g_oldContext=c;
 if(!SameContext(c,g_oldContext)) return;
 for(int j=0;j<g_oldCount;++j) if(g_old[j].guid==guid) {
     // Identity is revalidated by discovery and at dispatch; never trust a stale ID.
     if(g_old[j].neighbor==neighbor) g_old[j].age=age;
     return;
 }
 if(g_oldCount>=64) return;
 g_old[g_oldCount].guid=guid;g_old[g_oldCount].neighbor=neighbor;g_old[g_oldCount].age=age;g_old[g_oldCount].waitHour=-1;g_old[g_oldCount].retryAt=0;++g_oldCount;
 g_api->Log("[AgeController] AUTO DEATH SCHEDULE guid=%08x NeighborID=%d day=%d age=%d pending=%d",guid,(int)neighbor,(int)S(c.sim,0x48),(int)age,g_oldCount);
}
static bool LifecycleBlocked(const ClockContext& c);
static void QueueNotice(const ClockContext& c,int guid,short neighbor,int kind);
static void Roster(const ClockContext& c, bool residential, bool ageToday) {
    typedef int (__thiscall *CountFn)(Bytes);
    typedef Bytes (__thiscall *LookupFn)(Bytes,int);
    int n=reinterpret_cast<CountFn>(g_api->exeBase+kCount.rva)(c.family);
    if(n<0 || n>64) {g_api->Log("[AgeController] ROSTER invalid count=%d",n);return;}
    bool home=residential && c.home==c.lot && c.familyId==c.globalFamily && !LifecycleBlocked(c);
    int eligible=0, aged=0;
    int seen[64]; int seenCount=0;
    for(int j=0;j<n;++j) {
        Bytes m=reinterpret_cast<LookupFn>(g_api->exeBase+kMember.rva)(c.family,j);
        if(!m) {g_api->Log("[AgeController] MEMBER index=%d missing",j);continue;}
        int guid=I(m,0);
        if(!guid) continue;
        bool duplicate=false;
        for(int k=0;k<seenCount;++k) if(seen[k]==guid) duplicate=true;
        if(duplicate) {g_api->Log("[AgeController] MEMBER duplicate guid=%08x; skipped",guid);continue;}
        seen[seenCount++]=guid;
        Bytes p=reinterpret_cast<LookupFn>(g_api->exeBase+kPersonByGuid.rva)(c.module,guid);
        Bytes r=reinterpret_cast<LookupFn>(g_api->exeBase+kNeighborByGuid.rva)(c.nbhd,guid);
        int recordAge=r?S(r,0x74+2*58):-1;
        int recordGender=r?S(r,0x74+2*65):-1;
        // SeasonsCore.cpp RainwearResolve uses Gender >= 2 to exclude pets.
        if(!p) {g_api->Log("[AgeController] MEMBER guid=%08x not instantiated; recordAge=%d recordGender=%d eligible=0 reason=%s",guid,recordAge,recordGender,recordGender>=2?"pet":"no-active-object");continue;}
        int id=S(p,0xF0), neighbor=S(p,0x5CA), age=S(p,0x600), family=S(p,0x606), type=S(p,0x5CC), gender=S(p,0x60E), ghost=S(p,0x614), away=S(p,0x63A);
        bool ok=home && id>0 && neighbor>0 && family==c.familyId && type==0 && gender>=0 && gender<=1 && !(ghost&1) && age>0 && r && recordGender==gender;
        eligible+=ok?1:0;
        g_api->Log("[AgeController] MEMBER guid=%08x ObjectID=%d NeighborID=%d PersonAge=%d recordAge=%d Family=%d type=%d gender=%d recordGender=%d ghost=%d away=%d eligible=%d",guid,id,neighbor,age,recordAge,family,type,gender,recordGender,ghost,away,(int)ok);
        if(gender>=2 || recordGender>=2) g_api->Log("[AgeController] PET EXCLUDED guid=%08x gender=%d recordGender=%d",guid,gender,recordGender);
        if(!ageToday || !ok) continue;
        // Never cross the engine's child/adult boundary by a raw age write.
        if(age<8) {
            g_api->Log("[AgeController] AGE HOLD guid=%08x age=%d reason=%s",guid,age,"below-test-range");continue;
        }
        // Verify that both engine lookups identify the same persistent record.
        Bytes byId=reinterpret_cast<LookupFn>(g_api->exeBase+kNeighborById.rva)(c.nbhd,neighbor);
        if(!r || r!=byId || recordAge!=age || S(r,0x74+2*61)!=family || S(r,0x74+2*65)!=gender || (S(r,0x74+2*68)&1)) {
            g_api->Log("[AgeController] AGE SKIP guid=%08x active=%d record=%d reason=identity-or-age-mismatch",guid,age,recordAge);continue;
        }
        if(CakeSkipDaily(c,p,r,guid,static_cast<short>(neighbor))) continue;
        if(age==17) {
            if(CakePending(c,guid,static_cast<short>(neighbor)))g_api->Log("[AgeController] CAKE CLOCK DEFER guid=%08x day=%d",guid,(int)S(c.sim,0x48));
            ScheduleChild(c,guid,static_cast<short>(neighbor));
            continue;
        }
        if(age>=g_config.deathAge) {ScheduleOld(c,guid,static_cast<short>(neighbor),static_cast<short>(age));continue;}
        if(age==g_config.deathAge-1&&!g_autoDeathReady) {g_api->Log("[AgeController] AUTO DEATH HOLD guid=%08x age=%d reason=unavailable",guid,age);continue;}
        // PersonData[58] is on the native persistent-field list (0x423AC1).
        // Keep the live and neighborhood copies coherent; let native saves run normally.
        volatile short* liveAge=reinterpret_cast<volatile short*>(const_cast<unsigned char*>(p)+0x600);
        volatile short* savedAge=reinterpret_cast<volatile short*>(const_cast<unsigned char*>(r)+0x74+2*58);
        short next=static_cast<short>(age+1);
        *liveAge=next; *savedAge=next;
        int liveAfter=*liveAge, recordAfter=*savedAge;
        if(liveAfter==next && recordAfter==next) ++aged;
        g_api->Log("[AgeController] AGE WRITE guid=%08x NeighborID=%d active=%d->%d record=%d->%d verified=%d",guid,neighbor,age,liveAfter,recordAge,recordAfter,(int)(liveAfter==next && recordAfter==next));
        int notice=NoticeKind(age,next,liveAfter==next&&recordAfter==next,g_config.deathAge);
        if(notice) QueueNotice(c,guid,static_cast<short>(neighbor),notice);
        if(next==g_config.deathAge&&liveAfter==next&&recordAfter==next) ScheduleOld(c,guid,static_cast<short>(neighbor),next);
    }
    g_api->Log("[AgeController] ROSTER members=%d eligible=%d home=%d aged=%d dailyEvent=%d",n,eligible,(int)home,aged,(int)ageToday);
}
// Death monitor and automatic death dispatch at a guarded interpreter yield.
static const OrigSig kTreeStart={0x749B7,16,{0xB8,0x04,0xEE,0x64,0x00,0xE8,0x63,0x02,0x1C,0x00,0x83,0xEC,0x20,0x53,0x56,0x57},0};
static const OrigSig kGosub={0x5E707,16,{0x55,0x8B,0xEC,0x83,0xEC,0x0C,0x53,0x8B,0x5D,0x14,0x56,0x8B,0x75,0x08,0x57,0x53},0};
static const OrigSig kInWorld={0x32644,16,{0x55,0x8B,0xEC,0x83,0xEC,0x18,0x83,0x65,0xEC,0,0x83,0x65,0xF0,0,0x8D,0x45},0};
static const OrigSig kInterpreterDispatch={0x74E01,16,{0x8B,0x06,0x57,0x53,0x8B,0xCE,0xFF,0x10,0x83,0xF8,0xFF,0x0F,0x84,0x8E,0,0},0};
static const OrigSig kPersonPrimitive={0x5CD1F,16,{0x55,0x8B,0xEC,0x56,0x8B,0x75,0x0C,0x66,0x8B,0x06,0x8D,0x56,0x04,0x25,0xFF,0x7F},0};
static void* g_treeTrampoline;
static void* g_primitiveTrampoline;
static bool g_deathReady;
static unsigned g_deathSequence;
struct DeathTrack { bool active; unsigned seq; ClockContext context; Bytes actor; int guid; short neighbor; bool finalized, automatic; int finalMinute; int startMinute,lastMinute,lastLogMinute,lostSince; unsigned keys[256]; unsigned count; };
static DeathTrack g_death;
static bool DeathRoot(unsigned id) {return id==393;}
static unsigned TreeId(Bytes frame) {return frame?(static_cast<unsigned short>(S(frame,0))&0x7FFFu):0;}
// TreeSim's vector at +0x10/+0x14 contains StackElem pointers (0x4754ac).
static int FrameCount(Bytes self) {
    unsigned b=static_cast<unsigned>(I(self,0x10)),e=static_cast<unsigned>(I(self,0x14));
    if(!b||e<b||((e-b)&3u)||e-b>128u*4u) return 0;
    return (e-b)/4;
}
static Bytes FrameAt(Bytes self,int index) {return P(P(self,0x10),4u*index);}
static bool DeathStack(Bytes self) {
    int n=FrameCount(self);
    for(int j=n-1;j>=0;--j) if(DeathRoot(TreeId(FrameAt(self,j)))) return true;
    return false;
}
static bool CurrentContext(ClockContext& c) {
    Bytes settings=P(reinterpret_cast<Bytes>(g_api->exeBase+0x2E486C),0);
    return settings && P(settings,0x1C) && ReadContext(P(settings,0x1C),c);
}
static Bytes PersonPointer(const ClockContext& c,Bytes candidate) {
    unsigned b=static_cast<unsigned>(I(c.module,0x84)),e=static_cast<unsigned>(I(c.module,0x88));
    if(!b||e<b||((e-b)&3u)||e-b>4096u*4u) return 0;
    for(unsigned j=0;j<(e-b)/4u;++j) if(P(reinterpret_cast<Bytes>(b),4*j)==candidate) return candidate;
    return 0;
}
static bool TraceOnce(unsigned key) {
    for(unsigned i=0;i<g_death.count;++i) if(g_death.keys[i]==key) return false;
    if(g_death.count>=256) return false;
    g_death.keys[g_death.count++]=key;
    if(g_death.count==256) g_api->Log("[AgeController] DEATH TRACE #%u limit=256 distinct events",g_death.seq);
    return true;
}
static int GameMinute(Bytes sim) {return int(S(sim,0x48))*1440+int(S(sim,0x10))*60+S(sim,0x1A);}
typedef Bytes (__thiscall *DeathLookup)(Bytes,int);
typedef int (__thiscall *DeathCount)(Bytes);
static Bytes Lookup(const OrigSig& sig,Bytes owner,int key) {return reinterpret_cast<DeathLookup>(g_api->exeBase+sig.rva)(owner,key);}
static int CountMembers(const ClockContext& c) {return reinterpret_cast<DeathCount>(g_api->exeBase+kCount.rva)(c.family);}
static bool ForeignSelected(const ClockContext& c);
static bool HomeContext(const ClockContext& c) {
    return c.home==c.lot && c.familyId==c.globalFamily && !ForeignSelected(c) && reinterpret_cast<ClockFn>(g_api->exeBase+kResidential.rva)(const_cast<unsigned char*>(c.sim));
}
static bool IsTracked(const ClockContext& c,int guid) {return g_death.active&&SameContext(c,g_death.context)&&g_death.guid==guid;}
// Travel preservation is scoped to an accepted native lot-change trigger and
// its explicit return. Never use a lifetime cache or a maximum observed age.
// 0x4FC7B2 sets the app's pending flag and target; no change if already pending.
// 0x588907 is the animator's native appearance initialization routine. Its
// 0x588BD7 instruction assigns PersonData[58] from string entry 14 (atoi).
// 0x4705F2 reads a string by one-based index and language (-1 = current).
static const OrigSig kTryChangeLots={0x5A399,16,{0x55,0x8B,0xEC,0x83,0xEC,0x20,0xA1,0x6C,0x48,0x6E,0,0x53,0x8B,0xD9,0x56,0x8B},0};
static const OrigSig kTravelTrigger={0xFC7B2,16,{0x80,0xB9,0x30,0x01,0,0,0,0x8D,0x81,0x30,0x01,0,0,0x75,0x25,0x66},0};
static const OrigSig kAppearanceInit={0x188907,16,{0xB8,0xDF,0xE8,0x65,0,0xE8,0x13,0xC3,0x0A,0,0x81,0xEC,0xA4,0x04,0,0},0};
static const OrigSig kAgeReadSite={0x188BD1,16,{0x8B,0x8E,0x38,0x01,0,0,0x66,0x89,0x81,0,0x06,0,0,0x8B,0x8E,0x80},0};
static const OrigSig kReadString={0x705F2,16,{0x55,0x8B,0xEC,0x51,0x56,0x8B,0xF1,0x57,0x8A,0x46,0x5D,0x88,0x45,0xFC,0x8A,0x45},0};
static const OrigSig kNeighborCopy={0x25AB3,16,{0x56,0x57,0x8B,0x7C,0x24,0x0C,0x85,0xFF,0x74,0x43,0x0F,0xBF,0x87,0xCA,0x05,0},0};
static const OrigSig kInventoryLookup={0x2A8E3,16,{0xB8,0x6A,0xC5,0x64,0x00,0xE8,0x37,0xA3,0x20,0x00,0x51,0x53,0x56,0x8B,0xF1,0x66},0};
static const OrigSig kInventoryAdd={0x1F38F,16,{0x55,0x8B,0xEC,0x83,0xEC,0x0C,0x66,0x83,0x7D,0x10,0x00,0x53,0x56,0x57,0x8B,0xF1},0};
static const OrigSig kInventoryRemove={0x1F56D,16,{0xB8,0xEC,0xBE,0x64,0x00,0xE8,0xAD,0x56,0x21,0x00,0x83,0xEC,0x10,0x53,0x33,0xDB},0};
static const OrigSig kFamilyLookup={0x25DB3,16,{0x8B,0x81,0x54,0x01,0x00,0x00,0x8B,0x89,0x58,0x01,0x00,0x00,0x3B,0xC1,0x74,0x17},0};
static const OrigSig kInventorySerialize={0x1F77B,16,{0x83,0x7C,0x24,0x08,0x40,0x56,0x8B,0xF1,0x7C,0x20,0x8B,0x4C,0x24,0x08,0x6A,0x01},0};
static const OrigSig kTokenSerialize={0x1F333,16,{0x83,0x7C,0x24,0x08,0x40,0x56,0x8B,0xF1,0x7C,0x2A,0x8B,0x4C,0x24,0x08,0x6A,0x01},0};
static const OrigSig kNeighborhoodSerialize={0x25540,16,{0x55,0x8B,0xEC,0x83,0x7D,0x0C,0x14,0x53,0x56,0x57,0x8B,0xF1,0x7D,0x04,0x6A,0x01},0};
static const OrigSig kLotZoning={0x2BA25,16,{0x8B,0x54,0x24,0x04,0x85,0xD2,0x75,0x05,0x6A,0x01,0x58,0xEB,0x20,0x8B,0x81,0x74},0};
static const OrigSig kSelectedPerson={0x45724,16,{0x55,0x8B,0xEC,0x83,0xEC,0x14,0x89,0x4D,0xEC,0x8B,0x45,0xEC,0x05,0x84,0x00,0x00},0};
static const OrigSig kNeighborhoodSave={0x25316,16,{0xB8,0x03,0xC2,0x64,0,0xE8,0x04,0xF9,0x20,0,0x81,0xEC,0x68,0x03,0,0},0};
static void* g_saveTrampoline;
static bool g_saveGuardReady;
static void* g_tryTravelTrampoline;
static void* g_travelTrampoline;
static void* g_appearanceTrampoline;
static bool g_travelReady, g_persistentReady;
struct TravelEntry {int guid; short neighbor,age,gender,base; bool done, sourceConflict, reconciled;};
struct TravelState {bool active,accepted,returning,awaySeen,persistent,preReturn; unsigned seq; Bytes nbhd; int family,home,target,previousLot,persistentTarget,departMinute,returnMinute,returnTicks,count; TravelEntry entries[64];};
static TravelState g_travel={};
static unsigned g_travelSeq;
static Bytes AppPointer() {return P(reinterpret_cast<Bytes>(g_api->exeBase+0x2F2A08),0);}
static Bytes SettingsPointer() {return P(reinterpret_cast<Bytes>(g_api->exeBase+0x2E486C),0);}
static int SourceLot() {Bytes settings=SettingsPointer();Bytes sim=settings?P(settings,0x1C):0;return sim?S(sim,0x24):0;}
// Block the host household even when native House and global family both
// point to the hosts. Fallback: selected, verified foreign type-1 person.
static bool ForeignSelected(const ClockContext& c);
static bool LifecycleBlocked(const ClockContext& c) {
    bool accepted=g_travelReady&&g_travel.active&&g_travel.accepted&&g_travel.nbhd==c.nbhd;
    if(VisitBlocksLifecycle(accepted,c.lot,g_travel.home,false)||(accepted&&g_travel.returning)) return true;
    // During return HomeContext itself remains available for reconciliation.
    return ForeignSelected(c);
}
static int ParseAge(const char* s) {
    if(!s||!*s) return 0;
    int n=0;
    for(int i=0;i<6;++i) {
        char ch=s[i]; if(!ch) return n>=8&&n<=32767?n:0;
        if(ch<'0'||ch>'9'||i==5) return 0;
        n=n*10+ch-'0'; if(n>32767) return 0;
    }
    return 0;
}
typedef const char* (__thiscall *ReadStringFn)(Bytes,int,int);
static int ResourceAge(Bytes resource) {return resource?ParseAge(reinterpret_cast<ReadStringFn>(g_api->exeBase+kReadString.rva)(resource,14,-1)):0;}
// Native GetPersonByGUID uses p+0x11C, then 0x45741B: def+0x60 -> GUID at +0x1C.
static int PersonGuid(Bytes p) {Bytes def=p?P(p,0x11C):0;Bytes meta=def?P(def,0x60):0;return meta?I(meta,0x1C):0;}
static int CachedBaseAge(Bytes p) {
    Bytes def=p?P(p,0x11C):0;Bytes meta=def?P(def,0x60):0;
    // 0x4580CC returns this cached STR resource for type 2, argument 0.
    // Do not call the resource loader or allocate resources in the hook.
    return meta&&S(meta,0x12)==2?ResourceAge(P(def,0x88)):0;
}
static void EndTravel(const char* reason) {
    if(g_travel.active) g_api->Log("[AgeController] TRAVEL END #%u reason=%s",g_travel.seq,reason);
    g_travel.active=false;g_travel.accepted=false;g_travel.count=0;g_travel.returning=false;g_travel.awaySeen=false;g_travel.persistent=false;g_travel.persistentTarget=0;g_travel.preReturn=false;g_travel.previousLot=0;
}
static int RosterOccurrences(const ClockContext& c,int guid) {
    int n=CountMembers(c), found=0;if(n<1||n>64) return 0;
    for(int j=0;j<n;++j) {Bytes m=Lookup(kMember,c.family,j);if(m&&I(m,0)==guid) ++found;}
    return found;
}
static bool TravelIdentity(const ClockContext& c,Bytes p,Bytes r,int guid,short neighbor,short gender) {
    return p&&r&&neighbor>0&&gender>=0&&gender<=1&&S(r,0)==neighbor&&
        Lookup(kNeighborById,c.nbhd,neighbor)==r&&S(p,0x5CA)==neighbor&&
        S(p,0xF0)>0&&FindPerson(S(p,0xF0))==p&&PersonGuid(p)==guid&&
        S(p,0x606)==c.familyId&&S(r,0x74+2*61)==c.familyId&&S(p,0x5CC)==0&&
        S(p,0x60E)==gender&&S(r,0x74+2*65)==gender&&!(S(p,0x614)&1)&&!(S(r,0x74+2*68)&1)&&
        RosterOccurrences(c,guid)==1;
}
// Inventory vector layout from Neighborhood::GetInventoryByNeighbourID and
// SimInventory::{AddToken,GetTokenAtIndex,RemoveTokenByIndex}. Read without
// creating an inventory; only the native add/remove APIs mutate it.
static bool VectorRange(Bytes owner,unsigned offset,unsigned stride,unsigned limit,unsigned& b,unsigned& n) {
    b=static_cast<unsigned>(I(owner,offset));unsigned end=static_cast<unsigned>(I(owner,offset+4));
    if(end<b||(!b&&end)||(end-b)%stride||(end-b)/stride>limit) return false;
    n=(end-b)/stride;return true;
}
static Bytes FindInventory(Bytes nbhd,short neighbor,bool& valid) {
    valid=false;unsigned b,n;if(!nbhd||!VectorRange(nbhd,0x194,4,32767,b,n)) return 0;
    Bytes found=0;
    for(unsigned i=0;i<n;++i) {Bytes p=P(reinterpret_cast<Bytes>(b),i*4);if(p&&S(p,0)==neighbor) {if(found) return 0;found=p;}}
    valid=true;return found;
}
static bool ReadTripTokens(Bytes inventory,PersistentTrip& t,bool& exists) {
    exists=false;if(!inventory) return false;
    unsigned b,n;if(!VectorRange(inventory,4,12,32767,b,n)) return false;
    TripTokenSet tokens;tokens.Init();
    for(unsigned i=0;i<n;++i) {
        Bytes tok=reinterpret_cast<Bytes>(b+i*12);if(static_cast<unsigned>(I(tok,0))!=kTravelTokenType) continue;
        exists=true;tokens.Accept(static_cast<unsigned>(I(tok,4)),S(tok,8));
    }
    return tokens.Decode(t);
}
// Do not remove anything if another mod uses our type with unknown key format.
// Remove only our known namespace; native API rebuilds vector, so reverse order.
static bool ClearTripTokens(Bytes inventory) {
    if(!inventory) return true;
    unsigned b,n;if(!VectorRange(inventory,4,12,32767,b,n)) return false;
    for(unsigned i=0;i<n;++i) {Bytes tok=reinterpret_cast<Bytes>(b+i*12);
        if(static_cast<unsigned>(I(tok,0))==kTravelTokenType&&TripField(static_cast<unsigned>(I(tok,4)))<0) return false;}
    typedef bool (__thiscall *Remove)(Bytes,short,short);
    for(unsigned i=n;i>0;--i) {
        if(!VectorRange(inventory,4,12,32767,b,n)||i>n) return false;
        Bytes tok=reinterpret_cast<Bytes>(b+(i-1)*12);
        if(static_cast<unsigned>(I(tok,0))==kTravelTokenType&&
            !reinterpret_cast<Remove>(g_api->exeBase+kInventoryRemove.rva)(inventory,static_cast<short>(i-1),-1)) return false;
    }
    return true;
}
// Marker uses a separate token type, bound to checksum of exact AGC2 data.
// Unknown/duplicate markers are not trusted or overwritten.
static bool ReadReturnMarker(Bytes inv,const PersistentTrip& t,bool& exists) {
    exists=false;if(!inv) return false;
    unsigned b,n;if(!VectorRange(inv,4,12,32767,b,n)) return false;
    bool match=false;
    for(unsigned i=0;i<n;++i) {Bytes tok=reinterpret_cast<Bytes>(b+i*12);
        if(static_cast<unsigned>(I(tok,0))!=kReturnTokenType) continue;
        if(exists) return false;exists=true;
        match=ReturnMarkerMatches(t,static_cast<unsigned>(I(tok,4)),S(tok,8));
    }
    return exists&&match;
}
static bool ClearReturnMarker(Bytes inv,const PersistentTrip& t) {
    bool exists=false;if(!ReadReturnMarker(inv,t,exists)) return !exists;
    unsigned b,n;if(!VectorRange(inv,4,12,32767,b,n)) return false;
    typedef bool (__thiscall *Remove)(Bytes,short,short);
    for(unsigned i=0;i<n;++i) {Bytes tok=reinterpret_cast<Bytes>(b+i*12);
        if(static_cast<unsigned>(I(tok,0))==kReturnTokenType) {
            if(!reinterpret_cast<Remove>(g_api->exeBase+kInventoryRemove.rva)(inv,static_cast<short>(i),-1)) return false;
            bool remains=false;ReadReturnMarker(inv,t,remains);return !remains;
        }
    }
    return false;
}
static bool StoreReturnMarker(Bytes inv,const PersistentTrip& t) {
    bool exists=false;if(ReadReturnMarker(inv,t,exists)) return true;if(exists) return false;
    typedef bool (__thiscall *Add)(Bytes,unsigned,unsigned,short);
    if(!reinterpret_cast<Add>(g_api->exeBase+kInventoryAdd.rva)(inv,kReturnTokenType,ReturnKey(t),1)) return false;
    return ReadReturnMarker(inv,t,exists);
}
static bool StoreTripToken(Bytes nbhd,const PersistentTrip& t) {
    unsigned v[kTravelFields];if(!EncodeTrip(t,v)) return false;
    bool valid;Bytes inv=FindInventory(nbhd,static_cast<short>(t.neighbor),valid);if(!valid) return false;
    if(!inv) {typedef Bytes (__thiscall *GetInv)(Bytes,short);inv=reinterpret_cast<GetInv>(g_api->exeBase+kInventoryLookup.rva)(nbhd,static_cast<short>(t.neighbor));}
    if(!inv||S(inv,0)!=t.neighbor) return false;
    PersistentTrip old={};bool oldExists=false;
    if(ReadTripTokens(inv,old,oldExists)) {if(!ClearReturnMarker(inv,old)) return false;}
    else {unsigned b,n;if(!VectorRange(inv,4,12,32767,b,n)) return false;for(unsigned i=0;i<n;++i) if(static_cast<unsigned>(I(reinterpret_cast<Bytes>(b+i*12),0))==kReturnTokenType) return false;}
    if(!ClearTripTokens(inv)) return false;
    unsigned b,n;if(!VectorRange(inv,4,12,32767,b,n)||n>32767-kTravelFields) return false;
    typedef bool (__thiscall *Add)(Bytes,unsigned,unsigned,short);
    for(int i=0;i<kTravelFields;++i) if(!reinterpret_cast<Add>(g_api->exeBase+kInventoryAdd.rva)(inv,kTravelTokenType,TripKey(i,v[i]),1)) {ClearTripTokens(inv);return false;}
    PersistentTrip read={};bool exists=false;
    bool ok=ReadTripTokens(inv,read,exists)&&SamePersistentTrip(t,read)&&read.guid==t.guid&&read.neighbor==t.neighbor&&read.age==t.age&&read.base==t.base&&read.gender==t.gender;
    if(!ok) ClearTripTokens(inv);return ok;
}
// AGC6 holds only a same-day birthday credit, not a stored age. Never overwrite
// a conflicting type/key, and only remove tokens verified against the owner.
static int CakeToken(const ClockContext& c,int guid,short neighbor,Bytes& inv,int& index,int& day) {
    bool valid=false;inv=FindInventory(c.nbhd,neighbor,valid);index=-1;day=-1;
    if(!valid) return -1;
    if(!inv) return 0;
    unsigned b,n;if(!VectorRange(inv,4,12,32767,b,n)) return -1;
    for(unsigned i=0;i<n;++i){Bytes tok=reinterpret_cast<Bytes>(b+12*i);if(unsigned(I(tok,0))!=cake::kTokenType)continue;
        unsigned key=unsigned(I(tok,4));
        if(index>=0||!cake::KeyMatches(key,unsigned(guid),neighbor,c.familyId,c.home,S(tok,8)))return -1;
        index=int(i);day=cake::KeyDay(key);
    }
    return index>=0?1:0;
}
static bool CakeRemoveToken(const ClockContext& c,int guid,short neighbor,int expectedDay) {
    Bytes inv=0;int index,day;int state=CakeToken(c,guid,neighbor,inv,index,day);
    if(state==0)return true;
    if(state!=1||day!=expectedDay)return false;
    typedef bool (__thiscall *Remove)(Bytes,short,short);
    if(!reinterpret_cast<Remove>(g_api->exeBase+kInventoryRemove.rva)(inv,short(index),-1))return false;
    return CakeToken(c,guid,neighbor,inv,index,day)==0;
}
static bool CakeStoreToken(const ClockContext& c,int guid,short neighbor,int day) {
    Bytes settings=SettingsPointer();if(!g_persistentReady||!settings||I(settings,0x44)<64||day<0||day>32767)return false;
    Bytes inv=0;int index,oldDay;int state=CakeToken(c,guid,neighbor,inv,index,oldDay);
    if(state<0)return false;
    if(state==1){if(oldDay==day)return true;if(oldDay>day||!CakeRemoveToken(c,guid,neighbor,oldDay))return false;
        if(CakeToken(c,guid,neighbor,inv,index,oldDay)!=0)return false;
    }
    if(!inv){typedef Bytes (__thiscall *GetInv)(Bytes,short);inv=reinterpret_cast<GetInv>(g_api->exeBase+kInventoryLookup.rva)(c.nbhd,neighbor);}
    unsigned b,n;if(!inv||S(inv,0)!=neighbor||!VectorRange(inv,4,12,32767,b,n)||n>=32767)return false;
    typedef bool (__thiscall *Add)(Bytes,unsigned,unsigned,short);
    if(!reinterpret_cast<Add>(g_api->exeBase+kInventoryAdd.rva)(inv,cake::kTokenType,cake::DayKey(unsigned(guid),neighbor,c.familyId,c.home,day),1))return false;
    return CakeToken(c,guid,neighbor,inv,index,oldDay)==1&&oldDay==day;
}
struct CakeCredit {bool used;ClockContext context;int guid;short neighbor;int day;};
static CakeCredit g_cakeCredits[64]; // fallback if native transition unexpectedly loses its token
static void CakeRememberCredit(const ClockContext& c,int guid,short neighbor,int day){
    for(auto& e:g_cakeCredits)if(!e.used||e.day!=day||!SameContext(e.context,c)||(e.guid==guid&&e.neighbor==neighbor)){e={true,c,guid,neighbor,day};return;}
}
static bool CakeSkipDaily(const ClockContext& c,Bytes p,Bytes r,int guid,short neighbor) {
    if(!g_cakeReady||!PersonPointer(c,p)||!TravelIdentity(c,p,r,guid,neighbor,S(p,0x60e)))return false;
    int day=S(c.sim,0x48),age=S(p,0x600),record=S(r,0xe8);
    Bytes inv=0;int index,markerDay;int state=CakeToken(c,guid,neighbor,inv,index,markerDay);
    if(state==1&&markerDay<day){bool removed=CakeRemoveToken(c,guid,neighbor,markerDay);g_api->Log("[AgeController] CAKE CREDIT EXPIRE guid=%08x day=%d verified=%d",guid,markerDay,(int)removed);}
    bool memory=false;for(const auto& e:g_cakeCredits)if(e.used&&SameContext(e.context,c)&&e.guid==guid&&e.neighbor==neighbor&&e.day==day)memory=true;
    if(age!=18||record!=18||(!memory&&(state!=1||markerDay!=day)))return false;
    int base=CachedBaseAge(p);
    if(cake::SkipDaily(age,record,base,day,state==1?markerDay:-1)|| (memory&&cake::SkipDaily(age,record,base,day,day))){
        g_api->Log("[AgeController] CAKE DAILY SKIP guid=%08x NeighborID=%d age=18 day=%d token=%d memory=%d",guid,(int)neighbor,day,(int)(state==1&&markerDay==day),(int)memory);return true;
    }
    return false;
}
static int LotZoning(Bytes nbhd,int lot) {
    if(!g_persistentReady||!nbhd||!TownLotRange(lot)) return 0;
    typedef int (__thiscall *ZoningFn)(Bytes,int);
    return reinterpret_cast<ZoningFn>(g_api->exeBase+kLotZoning.rva)(nbhd,lot);
}
static bool PersistentPublicLot(Bytes nbhd,int lot) {
    return g_persistentReady&&PersistentPublicLotAllowed(lot,LotZoning(nbhd,lot));
}
static bool IsPersistentSource(int lot) {
    Bytes settings=SettingsPointer();return settings&&PersistentPublicLot(P(settings,0x24),lot);
}
static void PersistTravel(int target,bool familyTrip) {
    if(!g_persistentReady||!g_travel.active||g_travel.persistent) return;
    Bytes settings=SettingsPointer();if(!settings||P(settings,0x24)!=g_travel.nbhd) return;
    int zoning=LotZoning(g_travel.nbhd,target);
    if(!PersistV4Destination(target,zoning,familyTrip,g_travel.home)) return;
    if(I(settings,0x44)<64) {g_api->Log("[AgeController] TRAVEL PERSIST SKIP reason=save-version-below-64");return;}
    int saved=0;
    for(int j=0;j<g_travel.count;++j) {
        TravelEntry& e=g_travel.entries[j];if(e.done||e.sourceConflict) continue;
        PersistentTrip t={static_cast<unsigned>(e.guid),e.neighbor,g_travel.family,g_travel.home,target,e.age,e.base,e.gender,g_travel.departMinute,g_travel.count};
        bool ok=StoreTripToken(g_travel.nbhd,t);if(ok) ++saved;
        g_api->Log("[AgeController] TRAVEL PERSIST STORE #%u guid=%08x NeighborID=%d age=%d base=%d verified=%d (native inventory; disk save pending)",g_travel.seq,e.guid,(int)e.neighbor,(int)e.age,(int)e.base,(int)ok);
    }
    g_travel.persistent=saved>0;g_travel.persistentTarget=target;
    g_api->Log("[AgeController] TRAVEL PERSIST CAPTURE #%u saved=%d total=%d family=%d home=%d destination=%d complete=%d",g_travel.seq,saved,g_travel.count,g_travel.family,g_travel.home,target,(int)(saved==g_travel.count));
}
static void FinishPersistentTravel(bool rejectedDeparture=false) {
    if(!g_persistentReady||!g_travel.persistent) return;
    Bytes settings=SettingsPointer();if(!settings||P(settings,0x24)!=g_travel.nbhd) return;
    for(int j=0;j<g_travel.count;++j) {
        TravelEntry& e=g_travel.entries[j];
        if(!CanClearTrip(e.reconciled,rejectedDeparture)) {
            bool valid=false,exists=false;Bytes inv=FindInventory(g_travel.nbhd,e.neighbor,valid);PersistentTrip t={};
            // No later recovery from a known source/age conflict or changed identity.
            if(e.done&&valid&&ReadTripTokens(inv,t,exists)&&t.guid==static_cast<unsigned>(e.guid)&&t.neighbor==e.neighbor&&t.family==g_travel.family&&t.home==g_travel.home&&t.target==g_travel.persistentTarget&&t.departMinute==g_travel.departMinute) ClearReturnMarker(inv,t);
            g_api->Log("[AgeController] TRAVEL PERSIST RETAIN #%u guid=%08x reason=not-reconciled",g_travel.seq,e.guid);continue;
        }
        bool valid,exists=false;Bytes inv=FindInventory(g_travel.nbhd,e.neighbor,valid);PersistentTrip t={};
        if(valid&&ReadTripTokens(inv,t,exists)&&t.guid==static_cast<unsigned>(e.guid)&&t.neighbor==e.neighbor&&t.family==g_travel.family&&t.home==g_travel.home&&t.target==g_travel.persistentTarget&&t.departMinute==g_travel.departMinute) {
            bool ok=ClearReturnMarker(inv,t)&&ClearTripTokens(inv);g_api->Log("[AgeController] TRAVEL PERSIST CLEAR #%u guid=%08x verified=%d (disk save pending)",g_travel.seq,e.guid,(int)ok);
        }
    }
}
static void MarkReturn(bool set) {
    if(!g_persistentReady||!g_travel.active||!g_travel.persistent) return;
    Bytes settings=SettingsPointer();if(!settings||P(settings,0x24)!=g_travel.nbhd) return;
    for(int j=0;j<g_travel.count;++j) {
        TravelEntry& e=g_travel.entries[j];bool valid,exists=false;
        Bytes inv=FindInventory(g_travel.nbhd,e.neighbor,valid);PersistentTrip t={};
        if(!valid||!ReadTripTokens(inv,t,exists)||t.guid!=static_cast<unsigned>(e.guid)||t.neighbor!=e.neighbor||t.family!=g_travel.family||t.home!=g_travel.home||t.target!=g_travel.persistentTarget||t.departMinute!=g_travel.departMinute||t.age!=e.age||t.base!=e.base||t.gender!=e.gender) continue;
        bool ok=set&&!e.sourceConflict?StoreReturnMarker(inv,t):ClearReturnMarker(inv,t);
        g_api->Log("[AgeController] TRAVEL RETURN MARK #%u guid=%08x set=%d verified=%d (native save pending)",g_travel.seq,e.guid,(int)set,(int)ok);
    }
}
// Normal home loads never apply unmarked (legacy AGC2) snapshots. Retain tokens for diagnostics:
// a failed recovery must not destroy the only persisted age evidence.
static void InspectHomeSnapshots(const ClockContext& c) {
    if(!g_persistentReady||g_travel.active||!HomeContext(c)) return;
    Bytes app=AppPointer();if(!app||app[0x130]) return;
    int n=CountMembers(c);if(n<1||n>64) return;
    for(int j=0;j<n;++j) {
        Bytes m=Lookup(kMember,c.family,j);if(!m) continue;int guid=I(m,0);if(!guid) continue;
        Bytes r=Lookup(kNeighborByGuid,c.nbhd,guid);if(!r) continue;short neighbor=S(r,0);
        bool valid,exists=false;Bytes inv=FindInventory(c.nbhd,neighbor,valid);PersistentTrip t={};
        if(valid&&ReadTripTokens(inv,t,exists)&&t.guid==static_cast<unsigned>(guid)&&t.neighbor==neighbor&&t.family==c.familyId&&t.home==c.home) {
            bool marker=false;bool marked=ReadReturnMarker(inv,t,marker);
            Bytes p=Lookup(kPersonByGuid,c.module,guid);
            if(!marked) {g_api->Log("[AgeController] TRAVEL PERSIST HOME RETAIN guid=%08x age=%d base=%d reason=%s",guid,t.age,t.base,marker?"invalid-return-marker":"no-explicit-return");continue;}
            if(!TravelIdentity(c,p,r,guid,neighbor,static_cast<short>(t.gender))||IsTracked(c,guid)) {g_api->Log("[AgeController] TRAVEL HOME RECOVERY SKIP guid=%08x reason=identity",guid);continue;}
            int a=S(p,0x600),b=S(r,0x74+2*58),base=CachedBaseAge(p);
            if(!base) {g_api->Log("[AgeController] TRAVEL HOME RECOVERY SKIP guid=%08x reason=resource-unavailable",guid);continue;}
            if(!HomeRecoveryAllowed(marked,t.age,a,b,t.base,base)) {
                // Consume only the marker on an unrelated age edit; leave evidence.
                bool cleared=ClearReturnMarker(inv,t);
                g_api->Log("[AgeController] TRAVEL HOME RECOVERY SKIP guid=%08x active=%d record=%d expected=%d base=%d markerCleared=%d reason=conflict",guid,a,b,t.age,base,(int)cleared);continue;
            }
            *reinterpret_cast<volatile short*>(const_cast<unsigned char*>(p)+0x600)=static_cast<short>(t.age);
            *reinterpret_cast<volatile short*>(const_cast<unsigned char*>(r)+0x74+2*58)=static_cast<short>(t.age);
            bool ok=S(p,0x600)==t.age&&S(r,0x74+2*58)==t.age;
            g_api->Log("[AgeController] TRAVEL HOME RECOVERY guid=%08x NeighborID=%d active=%d->%d record=%d->%d verified=%d",guid,neighbor,a,(int)S(p,0x600),b,(int)S(r,0x74+2*58),(int)ok);
            if(ok) {bool cleared=ClearReturnMarker(inv,t)&&ClearTripTokens(inv);g_api->Log("[AgeController] TRAVEL HOME RECOVERY CLEAR guid=%08x verified=%d (disk save pending)",guid,(int)cleared);}
        }
    }
}
// Public-lot House::family may be 0 or a synthetic family. Recover by the
// native traveler identity and the ORIGINAL Neighborhood family, not that pointer.
static bool RawTripContext(ClockContext& c) {
    Bytes settings=SettingsPointer();if(!settings) return false;
    c.nbhd=P(settings,0x24);c.sim=P(settings,0x1C);c.house=P(settings,0);
    if(!c.nbhd||!c.sim||!c.house) return false;
    c.module=P(c.house,0x14);c.lot=S(c.sim,0x24);c.globalFamily=S(c.sim,0x22);
    return c.module&&P(c.sim,0xB0)==c.module&&c.lot>0;
}
static bool PublicTripRaw(ClockContext& c) {
    return RawTripContext(c)&&PersistentPublicLot(c.nbhd,c.lot);
}
static bool PublicTripMember(const ClockContext& c,Bytes p,Bytes r,int guid,int family) {
    return p&&r&&guid&&PersonPointer(c,p)&&PersonGuid(p)==guid&&S(p,0x5CA)==S(r,0)&&S(r,0)>0&&
        Lookup(kNeighborById,c.nbhd,S(r,0))==r&&S(p,0x606)==family&&S(r,0x74+2*61)==family&&
        PublicPersonType(S(p,0x5CC))&&S(p,0x60E)>=0&&S(p,0x60E)<=1&&S(p,0x60E)==S(r,0x74+2*65)&&
        !(S(p,0x614)&1)&&!(S(r,0x74+2*68)&1);
}
static bool ForeignSelected(const ClockContext& c) {
    if(!g_persistentReady||!c.module||!c.nbhd||c.home!=c.lot) return false;
    typedef Bytes (__thiscall *SelectedFn)(Bytes);
    Bytes p=reinterpret_cast<SelectedFn>(g_api->exeBase+kSelectedPerson.rva)(c.module);
    if(!p||!PersonPointer(c,p)||S(p,0x5CC)!=1) return false;
    int family=S(p,0x606),guid=PersonGuid(p);
    if(family<=0||family==c.familyId||!guid) return false;
    Bytes r=Lookup(kNeighborByGuid,c.nbhd,guid),f=Lookup(kFamilyLookup,c.nbhd,family);
    return f&&I(f,0x10C)==family&&I(f,0x110)>0&&I(f,0x110)!=c.lot&&PublicTripMember(c,p,r,guid,family);
}
// Lifecycle guards share the verified native appearance and save hooks, but
// never use the trip snapshot or write on a foreign lot. No global age cache.
static bool g_lifecycleReady;
struct LifeEntry {int guid;short neighbor,gender,age,base;bool retired;};
struct LifeScope {bool active;ClockContext context;int start,end,count;unsigned seq;LifeEntry entries[64];};
static LifeScope g_deathHouse={},g_transitionHouse={};
// One bounded native birth transaction per cradle; no new persistent token.
struct BabyEvent {bool used,creating,pupate,dna;unsigned seq;ClockContext context;LifeScope life;int cradleGuid,cradleId,guid,neighbor,start;unsigned stable,ticks;int traceMinute,traceMask,initialRecordAge,stableObject;unsigned char occupied[4096];};
static BabyEvent g_babies[8];
static bool g_babyReady;static void* g_babyTrampoline;static unsigned g_babySeq;
static void DropBaby(BabyEvent& e,const char* why){if(e.used)g_api->Log("[AgeController] BABY EVENT END #%u cradle=%d guid=%08x neighbor=%d reason=%s",e.seq,e.cradleId,e.guid,e.neighbor,why);e.life.active=false;e.used=e.creating=false;}
static void ClearBabies(const char* why){for(auto& e:g_babies)if(e.used)DropBaby(e,why);}
static bool BabiesPending(){for(const auto& e:g_babies)if(e.used)return true;return false;}

static int g_lifeLastClock=-1;
static void DeathSample(const ClockContext& c,const char* stage,bool force,bool saveBoundary=false);
static void* g_neighborCopyTrampoline;
static bool LifeHome(const ClockContext& c) {
    return g_lifecycleReady&&!g_travel.active&&HomeContext(c)&&!LifecycleBlocked(c);
}
static bool LifeMember(const ClockContext& c,Bytes p,Bytes r,const LifeEntry& e) {
    return p&&r&&PersonPointer(c,p)&&TravelIdentity(c,p,r,e.guid,e.neighbor,e.gender)&&!DeathStack(p)&&!IsTracked(c,e.guid);
}
static bool CaptureLifeEntry(const ClockContext& c,int guid,LifeEntry& e) {
    Bytes p=Lookup(kPersonByGuid,c.module,guid),r=Lookup(kNeighborByGuid,c.nbhd,guid);
    if(!p||!r||!PersonPointer(c,p)) return false;
    e.guid=guid;e.neighbor=S(p,0x5CA);e.gender=S(p,0x60E);e.age=S(p,0x600);e.base=0;e.retired=false;
    if(!LifeMember(c,p,r,e)||S(r,0x74+2*58)!=e.age) return false;
    e.base=static_cast<short>(CachedBaseAge(p));
    return LifeAgePair(e.age,e.base,e.age,e.age);
}
static void CaptureLifeScope(LifeScope& scope,const ClockContext& c,int exclude,unsigned seq,int span,const char* phase) {
    scope.active=false;scope.count=0;
    if(!LifeHome(c)) return;
    int n=CountMembers(c);if(n<1||n>64) return;
    scope.context=c;scope.start=GameMinute(c.sim);scope.end=scope.start+span;scope.seq=seq;
    for(int j=0;j<n;++j) {
        Bytes m=Lookup(kMember,c.family,j);int guid=m?I(m,0):0;
        if(!guid||guid==exclude) continue;
        LifeEntry& e=scope.entries[scope.count];
        if(CaptureLifeEntry(c,guid,e)) {
            ++scope.count;
            g_api->Log("[AgeController] LIFE SNAPSHOT #%u phase=%s guid=%08x NeighborID=%d age=%d base=%d",seq,phase,guid,(int)e.neighbor,(int)e.age,(int)e.base);
        }
    }
    scope.active=scope.count>0;
    g_api->Log("[AgeController] LIFE CAPTURE #%u phase=%s count=%d",seq,phase,scope.count);
}
static bool LifeScopeValid(const LifeScope& s,const ClockContext& c) {
    return s.active&&SameContext(s.context,c)&&LifeHome(c)&&LifeWindow(s.start,s.end,GameMinute(c.sim));
}
static bool RepairLifeMember(const ClockContext& c,LifeEntry& e,unsigned seq,const char* phase) {
    if(e.retired||g_activeSequence) return false;
    Bytes p=Lookup(kPersonByGuid,c.module,e.guid),r=Lookup(kNeighborByGuid,c.nbhd,e.guid);
    // Missing instance can be transient. Never write to an incomplete identity.
    if(!LifeMember(c,p,r,e)) return false;
    int a=S(p,0x600),b=S(r,0x74+2*58),base=CachedBaseAge(p);
    if(!base) return false;
    if(base!=e.base||!LifeAgePair(e.age,e.base,a,b)) {
        e.retired=true;
        g_api->Log("[AgeController] LIFE RETIRE #%u phase=%s guid=%08x active=%d record=%d expected=%d base=%d currentBase=%d reason=conflict",seq,phase,e.guid,a,b,(int)e.age,(int)e.base,base);
        return false;
    }
    if(a==e.age&&b==e.age) return true;
    *reinterpret_cast<volatile short*>(const_cast<unsigned char*>(p)+0x600)=e.age;
    *reinterpret_cast<volatile short*>(const_cast<unsigned char*>(r)+0x74+2*58)=e.age;
    bool ok=S(p,0x600)==e.age&&S(r,0x74+2*58)==e.age;
    g_api->Log("[AgeController] LIFE AGE FIX #%u phase=%s guid=%08x NeighborID=%d active=%d->%d record=%d->%d verified=%d",seq,phase,e.guid,(int)e.neighbor,a,(int)S(p,0x600),b,(int)S(r,0x74+2*58),(int)ok);
    return ok;
}
static void RepairLifeScope(LifeScope& scope,const ClockContext& c,const char* phase,int onlyGuid=0) {
    if(!scope.active) return;
    if(!LifeScopeValid(scope,c)) {scope.active=false;return;}
    for(int j=0;j<scope.count;++j) if(!onlyGuid||scope.entries[j].guid==onlyGuid) RepairLifeMember(c,scope.entries[j],scope.seq,phase);
}
// Synchronous transition: protect only other household members. Do not retain
// the old instance or restore the child across the native adult transition.
static bool BeginTransitionGuard(short id,unsigned seq) {
    if(!g_lifecycleReady||g_activeSequence||g_transitionHouse.active) return false;
    ClockContext c={};if(!CurrentContext(c)||!LifeHome(c)) return false;
    Bytes p=FindPerson(id);if(!p||!PersonPointer(c,p)||S(p,0x600)<=0||S(p,0x600)>=18) return false;
    int guid=PersonGuid(p);LifeEntry e={};if(!guid||!CaptureLifeEntry(c,guid,e)) return false;
    CaptureLifeScope(g_transitionHouse,c,guid,seq,1,"child-to-adult");return g_transitionHouse.active;
}
static void EndTransitionGuard(bool armed) {
    if(!armed) return;
    ClockContext c={};if(CurrentContext(c)) RepairLifeScope(g_transitionHouse,c,"after-child-to-adult");
    g_transitionHouse.active=false;
}
static void LifeTick(const ClockContext& c,const char* phase,int onlyGuid=0) {
    if(!g_lifecycleReady||g_activeSequence) return;
    if(g_deathHouse.active&&(!g_death.active&&!g_death.finalized)) g_deathHouse.active=false;
    RepairLifeScope(g_deathHouse,c,phase,onlyGuid);
    for(auto& e:g_babies)if(e.used&&e.life.active){
        if(!baby::AgeWindow(e.start,GameMinute(c.sim))||g_death.active||!SameContext(e.context,c))e.life.active=false;
        else RepairLifeScope(e.life,c,phase,onlyGuid);
    }
}
static bool HasLifeScopes() {if(g_deathHouse.active)return true;for(const auto& e:g_babies)if(e.used&&e.life.active)return true;return false;}
static void ClearLifeGuards() {ClearDiagnostics("lifecycle-context-reset");ClearCakeEvents("lifecycle-context-reset");ClearBabies("lifecycle-context-reset");g_deathHouse.active=false;g_transitionHouse.active=false;g_lifeLastClock=-1;}
static void LifeClock(const ClockContext& c) {
    if(!g_lifecycleReady) return;
    int now=GameMinute(c.sim);
    if(now==g_lifeLastClock) return;
    if(g_lifeLastClock>=0&&now<g_lifeLastClock) ClearLifeGuards();
    g_lifeLastClock=now;
    if(HasLifeScopes()) LifeTick(c,"clock");
}
static const OrigSig kBabyCreate={0x4AE48, 16,{0xB8,0xDC,0xD7,0x64,0x00,0xE8,0xD2,0x9D,0x1E,0x00,0x81,0xEC,0x6C,0x02,0x00,0x00},0};
static const OrigSig kBabyDispatch={0x522C6, 7,{0xE8,0x7D,0x8B,0xFF,0xFF,0xEB,0xE6},0};
static const OrigSig kBabyReturn={0x4B383, 16,{0x8B,0x45,0xF0,0x8B,0x4D,0x08,0xC7,0x45,0xEC,0x01,0x00,0x00,0x00,0xC6,0x45,0xFC},0};
static const OrigSig kBabyRecordGuid={0x1F73, 4,{0x8B,0x41,0x04,0xC3},0};
// Make New Character (0x13): ECX=cXObject, frame, operand pointer, ret 8.
// The only accepted path is the original Baby.iff: create child, node 3.
static Bytes BabyObjectById(const ClockContext& c,int id){
    unsigned b,n;if(id<=0||!VectorRange(c.module,0x18,4,65536,b,n)||unsigned(id)>n)return 0;
    Bytes p=P(reinterpret_cast<Bytes>(b),4u*unsigned(id-1));return p&&S(p,0xf0)==id?p:0;
}
static bool BabyCradleBusy(const ClockContext& c,const BabyEvent& e){
    unsigned ob,on;if(!VectorRange(c.module,0x18,4,65536,ob,on))return true;
    Bytes p=BabyObjectById(c,e.cradleId);if(!p||PersonGuid(p)!=e.cradleGuid)return false;
    // Cradle can continue its normal main tree; never interrupt the birth subtrees.
    unsigned b,n;if(!VectorRange(p,0x10,4,128,b,n))return true;
    for(unsigned j=0;j<n;++j){Bytes f=FrameAt(p,j);if(!f||baby::BirthTree(TreeId(f)))return true;}
    return false;
}
static bool CaptureOccupied(BabyEvent& e,const ClockContext& c){
    unsigned b,n;if(!VectorRange(c.nbhd,0x148,4,32767,b,n))return false;
    for(unsigned i=0;i<4096;++i)e.occupied[i]=0;
    for(unsigned i=0;i<n;++i)if(P(reinterpret_cast<Bytes>(b),i*4)){unsigned id=i+1;e.occupied[id>>3]|=static_cast<unsigned char>(1u<<(id&7));}
    return true;
}
static bool BabyHome(const ClockContext& c){Bytes app=AppPointer();return LifeHome(c)&&app&&!app[0x130]&&!g_activeSequence&&!g_death.active;}
typedef int (__thiscall *BabyCreateFn)(void*,Bytes,Bytes);
static int __fastcall HookBabyCreate(void* self,void*,Bytes frame,Bytes operands){
    BabyCreateFn original=reinterpret_cast<BabyCreateFn>(g_babyTrampoline);
    if(!g_babyReady||!frame||!operands||TreeId(frame)!=4112||S(frame,2)!=3||_ReturnAddress()!=reinterpret_cast<void*>(g_api->exeBase+0x522CB))return original(self,frame,operands);
    ClockContext c={};Bytes actor=reinterpret_cast<Bytes>(self);
    if(!CurrentContext(c)||!g_seen||!SameContext(c,g_last)||!BabyHome(c)||!actor)return original(self,frame,operands);
    int id=S(actor,0xf0),cradle=PersonGuid(actor),depth=FrameCount(actor),oldStack=S(frame,4);
    if(BabyObjectById(c,id)!=actor||depth<1||FrameAt(actor,depth-1)!=frame||!baby::Creation(unsigned(cradle),TreeId(frame),S(frame,2),operands)){
        g_api->Log("[AgeController] BABY CREATE SKIP cradle=%08x id=%d tree=%u pc=%d reason=identity-or-BHAV",cradle,id,TreeId(frame),(int)S(frame,2));return original(self,frame,operands);
    }
    BabyEvent* e=0;for(auto& slot:g_babies){if(slot.used&&slot.cradleId==id&&SameContext(slot.context,c))return original(self,frame,operands);if(!slot.used&&!e)e=&slot;}
    if(!e||!CaptureOccupied(*e,c)){g_api->Log("[AgeController] BABY CREATE SKIP id=%d reason=capacity-or-neighbor-vector",id);return original(self,frame,operands);}
    e->used=e->creating=true;e->seq=++g_babySeq;e->context=c;e->cradleId=id;e->cradleGuid=cradle;e->guid=e->neighbor=0;e->stable=e->ticks=0;e->start=GameMinute(c.sim);e->traceMinute=-1;e->traceMask=-1;e->initialRecordAge=-1;e->stableObject=0;e->pupate=e->dna=false;
    unsigned seq=e->seq;CaptureLifeScope(e->life,c,0,seq,60,"baby-to-child");
    g_api->Log("[AgeController] BABY CREATE BEGIN #%u cradleGuid=%08x cradle=%d tree=4112 pc=3 stack=%d",seq,cradle,id,oldStack);
    int result=original(self,frame,operands);
    // Re-resolve the cradle and its top frame before reading the native output.
    ClockContext after={};if(!e->used||e->seq!=seq)return result;
    e->creating=false;
    if(!CurrentContext(after)||!SameContext(c,after)||!BabyHome(after)){DropBaby(*e,"context-changed");return result;}
    LifeTick(after,"after-baby-create");
    Bytes fresh=BabyObjectById(after,id);if(result!=1||fresh!=actor||PersonGuid(fresh)!=cradle||FrameCount(fresh)!=depth||FrameAt(fresh,depth-1)!=frame){DropBaby(*e,"native-result-or-frame");return result;}
    int neighbor=S(frame,4);Bytes r=Lookup(kNeighborById,after.nbhd,neighbor);int guid=r?I(r,4):0;
    if(!baby::NewRecord(e->occupied,neighbor,guid,result)||!r||S(r,0)!=neighbor||!P(r,8)||Lookup(kNeighborByGuid,after.nbhd,guid)!=r){DropBaby(*e,"unverified-new-neighbor");return result;}
    e->neighbor=neighbor;e->guid=guid;e->initialRecordAge=S(r,0x74+2*58);
    g_api->Log("[AgeController] BABY CREATE RESULT #%u guid=%08x NeighborID=%d result=%d newRecord=1; wait for pupate and DNA",seq,guid,neighbor,result);
    return result;
}
static void BabyTick(const ClockContext& c,bool allowAuto){
    for(auto& e:g_babies){
        if(!e.used||e.creating)continue;
        if(!SameContext(e.context,c)){DropBaby(e,"context-changed");continue;}
        if(!BabyHome(c)){DropBaby(e,"home-guard");continue;}
        int now=GameMinute(c.sim);
        if(!baby::Window(e.start,now)){g_api->Log("[AgeController] BABY WINDOW #%u elapsed=%d limit=60 lastState=%d",e.seq,now-e.start,e.traceMask);DropBaby(e,"time-window");continue;}
        if(!allowAuto){if(e.traceMask!=-2||now-e.traceMinute>=5){g_api->Log("[AgeController] BABY WAIT #%u elapsed=%d allowAuto=0",e.seq,now-e.start);e.traceMask=-2;e.traceMinute=now;}e.stable=0;continue;}
        if(S(c.sim,0x32)==0&&++e.ticks>7200){DropBaby(e,"timeout");continue;}
        Bytes r=Lookup(kNeighborById,c.nbhd,e.neighbor);if(!r||I(r,4)!=e.guid||Lookup(kNeighborByGuid,c.nbhd,e.guid)!=r){DropBaby(e,"record-changed");continue;}
        bool cradleBusy=BabyCradleBusy(c,e);
        Bytes p=Lookup(kPersonByGuid,c.module,e.guid);
        bool identity=p&&PersonPointer(c,p)&&P(r,8)&&TravelIdentity(c,p,r,e.guid,static_cast<short>(e.neighbor),S(p,0x60e))&&S(p,0x63a)==0&&!DeathStack(p)&&!IsTracked(c,e.guid);
        bool inWorld=identity&&reinterpret_cast<ClockFn>(g_api->exeBase+kInWorld.rva)(const_cast<unsigned char*>(p));
        // Diagnostic-only reads of the existing verified record and live person.
        // Never read PersonData on a generic object or write any new character data.
        Bytes live=(p&&PersonPointer(c,p))?p:0;
        int liveAge=live?S(live,0x600):-1,recordAge=S(r,0xe8),base=live?CachedBaseAge(live):-1;
        int roster=RosterOccurrences(c,e.guid),recordFamily=S(r,0x74+2*61),liveFamily=live?S(live,0x606):-1;
        Bytes cradle=BabyObjectById(c,e.cradleId);if(cradle&&PersonGuid(cradle)!=e.cradleGuid)cradle=0;
        int depth=cradle?FrameCount(cradle):0;Bytes top=depth?FrameAt(cradle,depth-1):0;
        int mask=(live?1:0)|(identity?2:0)|(inWorld?4:0)|(cradleBusy?8:0)|(roster==1?16:0)|(liveAge==9?32:0)|(recordAge==9?64:0)|(base==9?128:0)|(recordFamily==c.familyId?256:0)|(cradle?512:0);
        if(mask!=e.traceMask||now-e.traceMinute>=5){
            e.traceMask=mask;e.traceMinute=now;
            g_api->Log("[AgeController] BABY WAIT #%u elapsed=%d allowAuto=1 live=%d object=%d liveAge=%d recordAge=%d base=%d family=%d/%d expectedFamily=%d roster=%d identity=%d inWorld=%d pd87=%d gender=%d/%d cradlePresent=%d cradleBusy=%d tree=%u pc=%d depth=%d",e.seq,now-e.start,(int)(live!=0),live?(int)S(live,0xf0):-1,liveAge,recordAge,base,liveFamily,recordFamily,c.familyId,roster,(int)identity,(int)inWorld,live?(int)S(live,0x63a):-1,live?(int)S(live,0x60e):-1,(int)S(r,0x74+2*65),(int)(cradle!=0),(int)cradleBusy,TreeId(top),top?(int)S(top,2):-1,depth);
        }
        // A genuine native birth can leave PersonData[58] in the newly allocated
        // neighbor record at zero even after the active child is fully initialized.
        // Observe two successive eligible outer pumps of the same object before
        // synchronizing only that new record. Leave all other mismatches blocked.
        const bool initialize=baby::InitializeRecord(e.initialRecordAge,liveAge,recordAge,base,cradle!=0,cradleBusy,inWorld,identity,e.pupate,e.dna);
        const bool ready=baby::Ready(liveAge,recordAge,base,cradleBusy,inWorld,identity);
        if(!initialize&&!ready){e.stable=0;e.stableObject=0;continue;}
        short obj=S(p,0xf0);
        if(e.stableObject!=obj){e.stableObject=obj;e.stable=0;}
        if(++e.stable<2)continue;
        if(initialize){
            // No native callback or save between the verified reads and this write.
            volatile short* age=reinterpret_cast<volatile short*>(const_cast<unsigned char*>(r)+0x74+2*58);
            if(*age!=0){e.stable=0;continue;}
            *age=9;
            bool ok=*age==9&&S(p,0x600)==9&&CachedBaseAge(p)==9;
            g_api->Log("[AgeController] BABY RECORD AGE INIT #%u guid=%08x NeighborID=%d active=9 record=0->%d base=9 verified=%d",e.seq,e.guid,e.neighbor,(int)*age,(int)ok);
            if(!ok){DropBaby(e,"new-record-age-verification");continue;}
        }
        if(!baby::Ready(S(p,0x600),S(r,0xe8),CachedBaseAge(p),cradleBusy,inWorld,identity)){e.stable=0;continue;}
        LifeTick(c,"before-baby-editor");
        g_api->Log("[AgeController] BABY CHILD READY #%u guid=%08x NeighborID=%d ObjectID=%d active=9 record=9 base=9 cradleBusy=0",e.seq,e.guid,e.neighbor,obj);
        AppearanceQueueNewChild(e.guid,static_cast<short>(e.neighbor),obj);
        DropBaby(e,"editor-queued");
    }
}
// Neighborhood::CopyPersonData 0x425AB3: ECX=neighborhood, one stack arg,
// ret 4. Preserve native EAX, never retain a live pointer after the call.
typedef unsigned (__thiscall *NeighborCopyFn)(void*,Bytes);
static unsigned __fastcall HookNeighborCopy(void* self,void*,Bytes p) {
    ClockContext c={};int guid=0,beforeRecord=-1,neighbor=0;
    if(g_lifecycleReady&&HasLifeScopes()&&!g_activeSequence&&CurrentContext(c)&&c.nbhd==reinterpret_cast<Bytes>(self)&&LifeHome(c)&&p&&PersonPointer(c,p)) {
        guid=PersonGuid(p);
        if(guid) {
            LifeTick(c,"before-neighbor-copy",guid);
            Bytes r=Lookup(kNeighborByGuid,c.nbhd,guid);
            if(r&&S(r,0)==S(p,0x5CA)&&Lookup(kNeighborById,c.nbhd,S(r,0))==r) {neighbor=S(r,0);beforeRecord=S(r,0x74+2*58);}
        }
    }
    unsigned result=reinterpret_cast<NeighborCopyFn>(g_neighborCopyTrampoline)(self,p);
    ClockContext after={};
    if(guid&&CurrentContext(after)&&SameContext(c,after)) {
        Bytes r=Lookup(kNeighborByGuid,after.nbhd,guid);
        if(neighbor>0&&r&&S(r,0)==neighbor&&Lookup(kNeighborById,after.nbhd,neighbor)==r&&S(r,0x74+2*58)!=beforeRecord)
            g_api->Log("[AgeController] LIFE NATIVE COPY guid=%08x NeighborID=%d record=%d->%d caller=%p",guid,neighbor,beforeRecord,(int)S(r,0x74+2*58),_ReturnAddress());
        LifeTick(after,"after-neighbor-copy",guid);
    }
    return result;
}

// Validate against ORIGINAL family, not the current House::family (Visit Lots).
// Do not write to previews, ghosts, moved-out people, or unrelated age changes.
static bool RepairTripMember(const ClockContext& raw,TravelEntry& e,const char* phase) {
    if(!g_travel.active||!g_travel.accepted||raw.nbhd!=g_travel.nbhd||e.done||e.sourceConflict||g_activeSequence) return false;
    Bytes f=Lookup(kFamilyLookup,raw.nbhd,g_travel.family);if(!f||I(f,0x10C)!=g_travel.family||I(f,0x110)!=g_travel.home) return false;
    ClockContext c=raw;c.family=f;c.familyId=g_travel.family;c.home=g_travel.home;
    Bytes p=Lookup(kPersonByGuid,c.module,e.guid),r=Lookup(kNeighborByGuid,c.nbhd,e.guid);
    if(!PublicTripMember(c,p,r,e.guid,g_travel.family)||S(p,0x5CA)!=e.neighbor||S(p,0x60E)!=e.gender||RosterOccurrences(c,e.guid)!=1||(g_death.active&&g_death.context.nbhd==c.nbhd&&g_death.guid==e.guid)||DeathStack(p)) return false;
    int a=S(p,0x600),b=S(r,0x74+2*58),base=CachedBaseAge(p);
    if(!EarlyRestoreAllowed(e.age,a,b,e.base,base,e.sourceConflict)) return false;
    if(a==e.age&&b==e.age) return true;
    *reinterpret_cast<volatile short*>(const_cast<unsigned char*>(p)+0x600)=e.age;
    *reinterpret_cast<volatile short*>(const_cast<unsigned char*>(r)+0x74+2*58)=e.age;
    bool ok=S(p,0x600)==e.age&&S(r,0x74+2*58)==e.age;
    g_api->Log("[AgeController] TRAVEL EARLY FIX #%u phase=%s guid=%08x NeighborID=%d active=%d->%d record=%d->%d verified=%d",g_travel.seq,phase,e.guid,(int)e.neighbor,a,(int)S(p,0x600),b,(int)S(r,0x74+2*58),(int)ok);
    return ok;
}
static void RepairTripBeforeSave(const char* phase) {
    if(!g_persistentReady||!g_travel.active||!g_travel.accepted||(!g_travel.preReturn&&!g_travel.returning)) return;
    ClockContext c={};if(!RawTripContext(c)||c.nbhd!=g_travel.nbhd||(c.lot!=g_travel.home&&c.lot!=g_travel.target&&c.lot!=g_travel.previousLot)) {g_api->Log("[AgeController] TRAVEL SAVE GUARD SKIP phase=%s reason=raw-context",phase);return;}
    int verified=0;for(int j=0;j<g_travel.count;++j) if(RepairTripMember(c,g_travel.entries[j],phase)) ++verified;
    g_api->Log("[AgeController] TRAVEL SAVE GUARD #%u phase=%s lot=%d verified=%d total=%d",g_travel.seq,phase,c.lot,verified,g_travel.count);
}
// Only called from the verified TryChangeLots pre-return path. No new
// departure tokens or away-recovery for these regions. Store all captured
// living household records (including absent home members), not just actor.
static void PersistExtraReturn(const ClockContext& raw) {
    if(!g_saveGuardReady||!g_persistentReady||!g_travel.active||!g_travel.accepted||!g_travel.preReturn||g_travel.persistent||g_activeSequence||
       raw.nbhd!=g_travel.nbhd||!ExtraReturnDestination(raw.lot,g_travel.home)||raw.lot!=g_travel.target) return;
    Bytes settings=SettingsPointer();if(!settings||I(settings,0x44)<64) return;
    Bytes f=Lookup(kFamilyLookup,raw.nbhd,g_travel.family);
    if(!f||I(f,0x10C)!=g_travel.family||I(f,0x110)!=g_travel.home) return;
    ClockContext c=raw;c.family=f;c.familyId=g_travel.family;c.home=g_travel.home;
    int saved=0;
    for(int j=0;j<g_travel.count;++j) {
        TravelEntry& e=g_travel.entries[j];
        Bytes r=Lookup(kNeighborByGuid,c.nbhd,e.guid),p=Lookup(kPersonByGuid,c.module,e.guid);
        bool identity=r&&S(r,0)==e.neighbor&&Lookup(kNeighborById,c.nbhd,e.neighbor)==r&&S(r,0x74+2*61)==c.familyId&&
            S(r,0x74+2*65)==e.gender&&e.gender>=0&&e.gender<=1&&!(S(r,0x74+2*68)&1)&&RosterOccurrences(c,e.guid)==1&&
            !(g_death.active&&g_death.context.nbhd==c.nbhd&&g_death.guid==e.guid);
        bool liveOK=!p||(PublicTripMember(c,p,r,e.guid,c.familyId)&&!DeathStack(p)&&
            EarlyRestoreAllowed(e.age,S(p,0x600),S(r,0x74+2*58),e.base,CachedBaseAge(p),e.sourceConflict));
        bool ok=false;
        if(identity&&liveOK&&!e.done&&ReturnSnapshotRecordAllowed(e.age,e.base,S(r,0x74+2*58),e.sourceConflict)) {
            PersistentTrip t={static_cast<unsigned>(e.guid),e.neighbor,g_travel.family,g_travel.home,raw.lot,e.age,e.base,e.gender,g_travel.departMinute,g_travel.count};
            ok=StoreTripToken(c.nbhd,t);
        }
        if(ok) ++saved;
        g_api->Log("[AgeController] TRAVEL RETURN PERSIST STORE #%u guid=%08x NeighborID=%d age=%d base=%d verified=%d (native save pending)",g_travel.seq,e.guid,(int)e.neighbor,(int)e.age,(int)e.base,(int)ok);
    }
    g_travel.persistent=saved>0;g_travel.persistentTarget=raw.lot;
    g_api->Log("[AgeController] TRAVEL RETURN PERSIST CAPTURE #%u source=%d saved=%d total=%d complete=%d",g_travel.seq,raw.lot,saved,g_travel.count,(int)(saved==g_travel.count));
}
// Native Save returns an int error code, not bool. Do not force any save.
typedef int (__thiscall *NeighborhoodSaveFn)(void*,int);
static int __fastcall HookNeighborhoodSave(void* self,void*,int version) {
    bool relevant=g_saveGuardReady&&g_travel.active&&g_travel.accepted&&g_travel.nbhd==reinterpret_cast<Bytes>(self);
    unsigned seq=g_travel.seq;
    if(relevant) {g_api->Log("[AgeController] TRAVEL NATIVE SAVE BEGIN #%u source=%d preReturn=%d returning=%d version=%d",seq,SourceLot(),(int)g_travel.preReturn,(int)g_travel.returning,version);RepairTripBeforeSave("neighborhood-save");}
    ClockContext life={};bool homeSave=g_lifecycleReady&&CurrentContext(life)&&life.nbhd==reinterpret_cast<Bytes>(self)&&LifeHome(life);
    bool lifeRelevant=homeSave&&(HasLifeScopes()||g_death.active);
    if(lifeRelevant) {
        // If death finalized just before a save, do not wait for the next clock.
        if(g_death.active&&!g_activeSequence&&SameContext(life,g_death.context)) DeathSample(life,"BEFORE-SAVE",false,true);
        LifeTick(life,"before-neighborhood-save");
        g_api->Log("[AgeController] LIFE NATIVE SAVE BEGIN lot=%d family=%d",life.lot,life.familyId);
    }
    int result=reinterpret_cast<NeighborhoodSaveFn>(g_saveTrampoline)(self,version);
    if(lifeRelevant) {g_api->Log("[AgeController] LIFE NATIVE SAVE END result=%d",result);ClockContext after={};if(CurrentContext(after)&&SameContext(life,after)) LifeTick(after,"after-neighborhood-save");}
    if(relevant) g_api->Log("[AgeController] TRAVEL NATIVE SAVE END #%u result=%d",seq,result);
    AppearanceAfterSave(self,result);
    return result;
}
static bool RecoverPublicTrip(const ClockContext& raw,int family,int target,int actorGuid) {
    if(!g_persistentReady||g_travel.active||!PersistentPublicLot(raw.nbhd,raw.lot)||family<=0||family>32767) return false;
    Bytes f=Lookup(kFamilyLookup,raw.nbhd,family);if(!f||I(f,0x10C)!=family) return false;
    int home=I(f,0x110);if(home<=0||home>32767||VacationLot(home)||home==raw.lot||
        (target>0&&target!=0xFFFF&&target!=home&&!PersistentPublicLot(raw.nbhd,target))) return false;
    ClockContext c=raw;c.family=f;c.familyId=family;c.home=home;
    int n=CountMembers(c);if(n<1||n>64) return false;
    PersistentTrip first={};int found=0;bool actorVerified=false,conflict=false;
    for(int j=0;j<n;++j) {
        Bytes m=Lookup(kMember,f,j);if(!m) continue;int guid=I(m,0);if(!guid||RosterOccurrences(c,guid)!=1) continue;
        Bytes r=Lookup(kNeighborByGuid,c.nbhd,guid);if(!r||S(r,0)<=0||Lookup(kNeighborById,c.nbhd,S(r,0))!=r||S(r,0x74+2*61)!=family||S(r,0x74+2*65)<0||S(r,0x74+2*65)>1||(S(r,0x74+2*68)&1)) continue;
        Bytes p=Lookup(kPersonByGuid,c.module,guid);
        if((!actorGuid||guid==actorGuid)&&PublicTripMember(c,p,r,guid,family)) actorVerified=true;
        bool valid,exists=false;Bytes inv=FindInventory(c.nbhd,S(r,0),valid);PersistentTrip t={};
        if(!valid||!ReadTripTokens(inv,t,exists)) {if(exists) {conflict=true;g_api->Log("[AgeController] TRAVEL PERSIST REJECT guid=%08x reason=invalid-token",guid);}continue;}
        if(t.guid!=static_cast<unsigned>(guid)||t.neighbor!=S(r,0)||t.family!=family||t.home!=home||t.gender!=S(r,0x74+2*65)||
           !PersistentPublicLot(c.nbhd,t.target)||!SameTripRegion(t.target,raw.lot)) {conflict=true;g_api->Log("[AgeController] TRAVEL PERSIST REJECT guid=%08x reason=identity-or-region",guid);continue;}
        if(found&&!SamePersistentTrip(first,t)) {conflict=true;continue;}
        if(!found) first=t;
        TravelEntry& e=g_travel.entries[found++];e.guid=guid;e.neighbor=static_cast<short>(t.neighbor);e.age=static_cast<short>(t.age);e.base=static_cast<short>(t.base);e.gender=static_cast<short>(t.gender);e.done=false;e.sourceConflict=false;e.reconciled=false;
    }
    if(found>first.memberCount) conflict=true;
    if(!actorVerified||!found||conflict) {if(found||conflict) g_api->Log("[AgeController] TRAVEL PERSIST RECOVER SKIP family=%d count=%d actorVerified=%d conflict=%d",family,found,(int)actorVerified,(int)conflict);return false;}
    g_travel.active=true;g_travel.accepted=true;g_travel.awaySeen=true;g_travel.returning=false;g_travel.persistent=true;
    g_travel.seq=++g_travelSeq;g_travel.nbhd=c.nbhd;g_travel.family=family;g_travel.home=home;g_travel.target=raw.lot;
    g_travel.previousLot=0;g_travel.preReturn=false;g_travel.persistentTarget=first.target;g_travel.departMinute=first.departMinute;g_travel.returnMinute=-1;g_travel.returnTicks=0;g_travel.count=found;
    g_api->Log("[AgeController] TRAVEL PERSIST RECOVER #%u family=%d home=%d publicLot=%d count=%d expectedCount=%d complete=%d departMinute=%d",g_travel.seq,family,home,raw.lot,found,first.memberCount,(int)(found==first.memberCount),first.departMinute);
    for(int j=0;j<found;++j) {TravelEntry& e=g_travel.entries[j];g_api->Log("[AgeController] TRAVEL PERSIST ENTRY #%u guid=%08x NeighborID=%d age=%d base=%d",g_travel.seq,e.guid,(int)e.neighbor,(int)e.age,(int)e.base);}
    return true;
}
static void RecoverFromActor(Bytes actor,int target) {
    if(g_travel.active||!g_persistentReady) return;ClockContext c={};
    if(!PublicTripRaw(c)||!PersonPointer(c,actor)) return;
    int guid=PersonGuid(actor),family=S(actor,0x606);Bytes r=guid?Lookup(kNeighborByGuid,c.nbhd,guid):0;
    if(PublicTripMember(c,actor,r,guid,family)) RecoverPublicTrip(c,family,target,guid);
}
static void RecoverFromTrigger(int target,int travelerGuid,short familyArg) {
    if(g_travel.active||!g_persistentReady) return;ClockContext c={};if(!PublicTripRaw(c)) return;
    if(IndividualTrigger(static_cast<unsigned>(travelerGuid),familyArg)) {Bytes r=Lookup(kNeighborByGuid,c.nbhd,travelerGuid),p=Lookup(kPersonByGuid,c.module,travelerGuid);
        if(r&&PublicTripMember(c,p,r,travelerGuid,S(r,0x74+2*61))) RecoverPublicTrip(c,S(r,0x74+2*61),target,travelerGuid);
    } else if(FamilyTrigger(static_cast<unsigned>(travelerGuid),familyArg)) RecoverPublicTrip(c,familyArg,target,0);
}
// At startup try only a positive native active family. When the game uses a
// synthetic vacation context, defer recovery until the actual travel actor.
static int g_vacationProbeMinute=-1,g_vacationProbeLot=-1;
static Bytes g_vacationProbeNbhd=0;
static void ProbePublicTrip() {
    if(g_travel.active||!g_persistentReady) return;ClockContext c={};if(!PublicTripRaw(c)) {g_vacationProbeLot=-1;return;}
    int now=GameMinute(c.sim);if(c.lot==g_vacationProbeLot&&c.nbhd==g_vacationProbeNbhd&&now>=g_vacationProbeMinute&&now-g_vacationProbeMinute<5) return;
    g_vacationProbeLot=c.lot;g_vacationProbeNbhd=c.nbhd;g_vacationProbeMinute=now;
    typedef Bytes (__thiscall *SelectedFn)(Bytes);
    Bytes actor=reinterpret_cast<SelectedFn>(g_api->exeBase+kSelectedPerson.rva)(c.module);
    if(actor) {RecoverFromActor(actor,0);if(g_travel.active) return;}
    if(c.globalFamily>0) RecoverPublicTrip(c,c.globalFamily,0,0);
}

static void CaptureTravel(const ClockContext& c,int target,bool familyTrip) {
    EndTravel("new-outbound");g_travel.seq=++g_travelSeq;g_travel.nbhd=c.nbhd;
    g_travel.family=c.familyId;g_travel.home=c.home;g_travel.target=target;g_travel.departMinute=GameMinute(c.sim);
    g_travel.returnMinute=-1;g_travel.returnTicks=0;g_travel.active=true;g_travel.accepted=false;
    int n=CountMembers(c);if(n<1||n>64) {EndTravel("invalid-roster");return;}
    for(int j=0;j<n;++j) {
        Bytes m=Lookup(kMember,c.family,j);if(!m) continue;
        int guid=I(m,0);if(!guid) continue;
        Bytes p=Lookup(kPersonByGuid,c.module,guid),r=Lookup(kNeighborByGuid,c.nbhd,guid);
        if(!p||!r) continue;
        short neighbor=S(p,0x5CA),gender=S(p,0x60E),age=S(p,0x600);
        if(!TravelIdentity(c,p,r,guid,neighbor,gender)||age<8||S(r,0x74+2*58)!=age||IsTracked(c,guid)) continue;
        int base=CachedBaseAge(p);if(!TravelSameStage(age,base)) base=0;
        TravelEntry& e=g_travel.entries[g_travel.count++];e.guid=guid;e.neighbor=neighbor;e.age=age;e.gender=gender;e.base=static_cast<short>(base);e.done=false;e.sourceConflict=false;e.reconciled=false;
        g_api->Log("[AgeController] TRAVEL SNAPSHOT #%u guid=%08x NeighborID=%d active=%d record=%d base=%d",g_travel.seq,guid,(int)neighbor,(int)age,(int)age,base);
    }
    g_api->Log("[AgeController] TRAVEL CAPTURE #%u family=%d home=%d target=%d count=%d dayMinute=%d",g_travel.seq,c.familyId,c.home,target,g_travel.count,g_travel.departMinute);
    if(!g_travel.count) EndTravel("no-verified-members");
    else PersistTravel(target,familyTrip);
}
// Ret 12. Only a newly accepted request is allowed to create/advance a trip.
// No hook on SaveGame/LoadGame (Visit Lots owns those).
typedef void (__thiscall *TravelTriggerFn)(void*,short,int,short);
static void __fastcall HookTravelTrigger(void* self,void*,short target,int travelerGuid,short familyArg) {
    Bytes app=reinterpret_cast<Bytes>(self);
    bool inspect=g_travelReady&&app&&app==AppPointer()&&app[0x130]==0&&target>0;
    int source=inspect?SourceLot():0;
    if(inspect&&IsPersistentSource(source)) RecoverFromTrigger(target,travelerGuid,familyArg);
    bool familyTrip=FamilyTrigger(static_cast<unsigned>(travelerGuid),familyArg);
    ClockContext c={};bool home=inspect&&CurrentContext(c)&&HomeContext(c);
    bool outbound=home&&target!=c.home&&!g_travel.active&&!LifecycleBlocked(c);
    bool candidate=g_travel.active&&!g_travel.accepted&&target==g_travel.target;
    // Capture before the request; acceptance is verified immediately after it.
    if(outbound) CaptureTravel(c,target,familyTrip&&familyArg==c.familyId);
    else if(inspect&&g_travel.active&&g_travel.accepted) PersistTravel(target,familyTrip&&familyArg==g_travel.family);
    reinterpret_cast<TravelTriggerFn>(g_travelTrampoline)(self,target,travelerGuid,familyArg);
    if(!inspect) return;
    bool accepted=app==AppPointer()&&app[0x130]!=0&&S(app,0x132)==target;
    g_api->Log("[AgeController] TRAVEL REQUEST source=%d target=%d travelerGuid=%08x familyArg=%d familyTrip=%d accepted=%d",source,(int)target,travelerGuid,(int)familyArg,(int)familyTrip,(int)accepted);
    if(!accepted) {if(outbound||candidate) {FinishPersistentTravel(true);EndTravel("trigger-rejected");}return;}
    if(!g_travel.active) return;
    if(outbound||candidate) {g_travel.accepted=true;g_api->Log("[AgeController] TRAVEL DEPARTURE ACCEPTED #%u target=%d",g_travel.seq,(int)target);return;}
    if(!g_travel.accepted) {EndTravel("candidate-target-mismatch");return;}
    Bytes settings=SettingsPointer();
    if(!settings||P(settings,0x24)!=g_travel.nbhd) {EndTravel("neighborhood-changed");return;}
    // Native public-lot context may not have a normal active Family pointer.
    // The simulator's source lot is enough to confirm the direction of return.
    if(g_travel.persistent&&source>0&&source!=g_travel.home) {
        bool match=false;
        if(IndividualTrigger(static_cast<unsigned>(travelerGuid),familyArg)) {Bytes r=Lookup(kNeighborByGuid,g_travel.nbhd,travelerGuid);match=r&&S(r,0x74+2*61)==g_travel.family;}
        else if(familyTrip) match=familyArg==g_travel.family;
        if(!match) {g_api->Log("[AgeController] TRAVEL PERSIST RETURN SKIP reason=request-family-mismatch travelerGuid=%08x familyArg=%d",travelerGuid,(int)familyArg);EndTravel("request-family-mismatch");return;}
    }
    if(target==g_travel.home&&source>0&&source!=g_travel.home) {
        g_travel.returning=true;g_travel.preReturn=false;g_travel.awaySeen=true;g_travel.returnTicks=0;g_travel.returnMinute=-1;MarkReturn(true);RepairTripBeforeSave("accepted-return");
        g_api->Log("[AgeController] TRAVEL RETURN REQUEST #%u source=%d home=%d",g_travel.seq,source,g_travel.home);
    } else if(source>0&&source!=g_travel.home&&target!=g_travel.home&&!g_travel.returning) {
        g_travel.awaySeen=true;g_travel.previousLot=source;g_travel.target=target;
        g_api->Log("[AgeController] TRAVEL CONTINUE #%u target=%d",g_travel.seq,(int)target);
    } else EndTravel("unexpected-request");
}
// The native travel function copies PersonData into Neighbor before setting the
// trigger. Capture at its entry, not after that copy. The trigger remains the
// sole acceptance authority; a candidate with no accepted request is discarded.
// Complete Collection epilogue 0x45A9C2: ret 16, EAX=1 on normal return.
typedef int (__thiscall *TryTravelFn)(void*,unsigned short,short,short,short);
static int __fastcall HookTryChangeLots(void* self,void*,unsigned short target,short hour,short minute,short mode) {
    unsigned seq=0;Bytes app=g_travelReady?AppPointer():0;ClockContext c={};
    if(g_travelReady&&app&&app[0x130]==0&&IsPersistentSource(SourceLot())) RecoverFromActor(reinterpret_cast<Bytes>(self),target);
    if(g_travelReady&&!g_travel.active&&app&&app[0x130]==0&&target>0&&target!=0xFFFF&&
       CurrentContext(c)&&HomeContext(c)&&!LifecycleBlocked(c)&&target!=c.home&&PersonPointer(c,reinterpret_cast<Bytes>(self))) {
        g_api->Log("[AgeController] TRAVEL NATIVE REQUEST source=%d target=%u mode=%d family=%d zoning=%d",c.lot,(unsigned)target,(int)mode,c.familyId,LotZoning(c.nbhd,target));
        CaptureTravel(c,target,mode==1);if(g_travel.active) seq=g_travel.seq;
    }
    if(g_travelReady&&g_travel.active&&g_travel.accepted) PersistTravel(target,mode==1);
    // Native 45A984 saves BEFORE 45A9B7 sets the change-lot trigger.
    // Prepare at entry, only for a captured living traveler heading home.
    unsigned returnSeq=0;
    if(g_persistentReady&&g_travel.active&&g_travel.accepted&&!g_travel.returning&&app&&app[0x130]==0&&
        (mode==0||mode==1)&&ExplicitHomeTarget(target,g_travel.home)&&SourceLot()!=g_travel.home&&SourceLot()==g_travel.target&&RawTripContext(c)&&c.nbhd==g_travel.nbhd) {
        Bytes actor=reinterpret_cast<Bytes>(self);int guid=PersonGuid(actor);Bytes r=guid?Lookup(kNeighborByGuid,c.nbhd,guid):0;
        if(PublicTripMember(c,actor,r,guid,g_travel.family)) {
            for(int j=0;j<g_travel.count;++j) if(g_travel.entries[j].guid==guid&&g_travel.entries[j].neighbor==S(actor,0x5CA)) {returnSeq=g_travel.seq;break;}
            if(returnSeq) {g_travel.preReturn=true;PersistExtraReturn(c);MarkReturn(true);RepairTripBeforeSave("before-native-return");}
        }
    }
    int result=reinterpret_cast<TryTravelFn>(g_tryTravelTrampoline)(self,target,hour,minute,mode);
    if(returnSeq&&g_travel.active&&g_travel.seq==returnSeq&&g_travel.preReturn&&!g_travel.returning) {MarkReturn(false);g_travel.preReturn=false;g_api->Log("[AgeController] TRAVEL RETURN NOT ACCEPTED #%u; marker removal pending save",returnSeq);}
    if(seq&&g_travel.active&&g_travel.seq==seq&&!g_travel.accepted) {FinishPersistentTravel(true);EndTravel("native-request-not-accepted");}
    return result;
}
// Corroborate the exact native initializer; during an explicit return repair
// only a registered live person with matching identity and stage. No STR edits.
typedef unsigned (__thiscall *AppearanceInitFn)(void*);
static unsigned __fastcall HookAppearanceInit(void* self,void*) {
    Bytes animator=reinterpret_cast<Bytes>(self),p=0;int slot=-1,before=0;unsigned seq=0;
    ClockContext lifeContext={};LifeEntry life={};bool lifeArmed=false;Bytes lifeP=0;
    if(g_lifecycleReady&&!g_activeSequence&&animator&&CurrentContext(lifeContext)&&LifeHome(lifeContext)) {
        lifeP=P(animator,0x138);
        if(lifeP&&PersonPointer(lifeContext,lifeP)) {
            int guid=PersonGuid(lifeP);
            lifeArmed=guid&&Lookup(kPersonByGuid,lifeContext.module,guid)==lifeP&&CaptureLifeEntry(lifeContext,guid,life);
        }
    }
    if(g_travelReady&&g_travel.active&&!g_activeSequence&&animator) {
        p=P(animator,0x138);
        int guid=PersonGuid(p);
        if(p&&guid) for(int j=0;j<g_travel.count;++j) {
            TravelEntry& e=g_travel.entries[j];
            if(!e.done&&e.guid==guid&&S(p,0x5CA)==e.neighbor) {slot=j;before=S(p,0x600);seq=g_travel.seq;break;}
        }
    }
    unsigned result=reinterpret_cast<AppearanceInitFn>(g_appearanceTrampoline)(self);
    if(lifeArmed&&P(animator,0x138)==lifeP) {
        ClockContext c={};if(CurrentContext(c)&&SameContext(c,lifeContext)&&LifeHome(c)) {
            Bytes fresh=Lookup(kPersonByGuid,c.module,life.guid),r=Lookup(kNeighborByGuid,c.nbhd,life.guid);
            if(fresh==lifeP&&LifeMember(c,fresh,r,life)) {
                int after=S(fresh,0x600),rec=S(r,0x74+2*58),source=ResourceAge(P(animator,0x280)),base=CachedBaseAge(fresh);
                if(after!=life.age||rec!=life.age) g_api->Log("[AgeController] LIFE NATIVE AGE guid=%08x NeighborID=%d before=%d after=%d record=%d source=%d base=%d caller=%p",life.guid,(int)life.neighbor,(int)life.age,after,rec,source,base,_ReturnAddress());
                if(LifeAppearanceReset(life.age,life.base,life.age,life.age,after,rec,source,base)) RepairLifeMember(c,life,0,"native-appearance");
            }
        }
    }
    if(slot<0||!g_travel.active||g_travel.seq!=seq||P(animator,0x138)!=p) return result;
    TravelEntry& e=g_travel.entries[slot];
    if(PersonGuid(p)!=e.guid||S(p,0x5CA)!=e.neighbor) return result;
    int after=S(p,0x600),base=ResourceAge(P(animator,0x280));
    // Learn the actual source first. Any early repair below requires a registered
    // person and fresh neighborhood lookup; no writes to previews.
    if(base&&after==base&&TravelSameStage(e.age,base)) {
        if(!e.base) e.base=static_cast<short>(base);
        else if(e.base!=base) e.sourceConflict=true;
    }
    g_api->Log("[AgeController] TRAVEL NATIVE AGE #%u guid=%08x NeighborID=%d before=%d after=%d source=%d expected=%d conflict=%d",seq,e.guid,(int)e.neighbor,before,after,base,(int)e.age,(int)e.sourceConflict);
    if(g_persistentReady&&g_travel.accepted&&g_travel.returning&&!e.sourceConflict&&base==e.base&&after==base) {
        ClockContext c={};if(RawTripContext(c)&&c.nbhd==g_travel.nbhd&&(c.lot==g_travel.home||c.lot==g_travel.target||c.lot==g_travel.previousLot)&&PersonPointer(c,p)&&Lookup(kPersonByGuid,c.module,e.guid)==p&&(before==e.age||before==base))
            RepairTripMember(c,e,"return-appearance");
    }
    return result;
}
// Reconcile only after an explicitly requested return to the captured home.
// Each field must be either the snapshot age or the verified resource age.
// Never restore across child/adult boundary or over unrelated changes.
static bool TravelReturnTick(const ClockContext& c) {
    if(!g_travelReady||!g_travel.active||!g_travel.accepted) return false;
    if(c.nbhd!=g_travel.nbhd) {EndTravel("neighborhood-changed");return false;}
    if(c.lot!=g_travel.home) {
        if(!g_travel.awaySeen) {g_travel.awaySeen=true;g_api->Log("[AgeController] TRAVEL AWAY #%u lot=%d",g_travel.seq,c.lot);}
        if(c.lot==g_travel.target) g_travel.previousLot=0;
        else if(!TripLotAllowed(c.lot,g_travel.target,g_travel.previousLot,g_travel.returning)) EndTravel("unexpected-lot");
        return false;
    }
    if(!HomeContext(c)||c.familyId!=g_travel.family) {EndTravel("home-family-mismatch");return false;}
    int now=GameMinute(c.sim);Bytes app=AppPointer();
    if(!g_travel.returning) {
        // If a normal home clock resumes without a return trigger, do not
        // confuse a canceled trip or a reload of an older save with travel.
        if(app&&app[0x130]==0&&(g_travel.awaySeen||now<g_travel.departMinute||now-g_travel.departMinute>1)) EndTravel("no-explicit-return");
        return false;
    }
    if(!app||app[0x130]!=0) return false;
    if(!ReturnClockAllowed(now,g_travel.departMinute,g_travel.persistent,g_travel.returning)) {EndTravel("home-clock-rewind");return false;}
    if(now<g_travel.departMinute&&g_travel.returnMinute<0) g_api->Log("[AgeController] TRAVEL PERSIST HOME CLOCK REWIND #%u now=%d depart=%d explicitReturn=1",g_travel.seq,now,g_travel.departMinute);
    if(g_travel.returnMinute<0) {g_travel.returnMinute=now;g_api->Log("[AgeController] TRAVEL HOME #%u family=%d lot=%d",g_travel.seq,c.familyId,c.lot);}
    ++g_travel.returnTicks;int remaining=0;bool fixed=false;
    for(int j=0;j<g_travel.count;++j) {
        TravelEntry& e=g_travel.entries[j];if(e.done) continue;
        Bytes p=Lookup(kPersonByGuid,c.module,e.guid),r=Lookup(kNeighborByGuid,c.nbhd,e.guid);
        if(!p||!r) {++remaining;continue;}
        e.done=true;
        if(!TravelIdentity(c,p,r,e.guid,e.neighbor,e.gender)||IsTracked(c,e.guid)) {
            g_api->Log("[AgeController] TRAVEL AGE SKIP #%u guid=%08x reason=identity-or-lifecycle",g_travel.seq,e.guid);continue;
        }
        int a=S(p,0x600),b=S(r,0x74+2*58),base=e.base;
        if(a==e.age&&b==e.age&&!e.sourceConflict) {e.reconciled=true;g_api->Log("[AgeController] TRAVEL AGE OK #%u guid=%08x NeighborID=%d age=%d",g_travel.seq,e.guid,(int)e.neighbor,a);continue;}
        // Cross-check the current resource, if available. A changed resource
        // is not assumed to be a reset. Never overwrite non-base edits.
        int currentBase=CachedBaseAge(p);
        if(!TravelResetAllowed(e.age,a,b,base,currentBase,e.sourceConflict)) {
            g_api->Log("[AgeController] TRAVEL AGE SKIP #%u guid=%08x NeighborID=%d active=%d record=%d expected=%d base=%d currentBase=%d reason=unverified-reset",g_travel.seq,e.guid,(int)e.neighbor,a,b,(int)e.age,base,currentBase);continue;
        }
        volatile short* liveAge=reinterpret_cast<volatile short*>(const_cast<unsigned char*>(p)+0x600);
        volatile short* recordAge=reinterpret_cast<volatile short*>(const_cast<unsigned char*>(r)+0x74+2*58);
        *liveAge=e.age;*recordAge=e.age;bool ok=*liveAge==e.age&&*recordAge==e.age;e.reconciled=ok;
        g_api->Log("[AgeController] TRAVEL AGE FIX #%u guid=%08x NeighborID=%d active=%d->%d record=%d->%d base=%d verified=%d",g_travel.seq,e.guid,(int)e.neighbor,a,(int)*liveAge,b,(int)*recordAge,base,(int)ok);
        fixed=ok||fixed;
    }
    if(!remaining) {
        bool all=true;for(int j=0;j<g_travel.count;++j) if(!g_travel.entries[j].reconciled) all=false;
        FinishPersistentTravel();EndTravel(all?"return-reconciled":"return-incomplete");
    }
    else if(now-g_travel.returnMinute>=5||g_travel.returnTicks>=256) {FinishPersistentTravel();EndTravel("return-window-expired");}
    return fixed;
}

static bool LiveOld(const ClockContext& c,Bytes p,Bytes r,short neighbor) {
    return p&&r&&neighbor>0&&S(p,0x5CA)==neighbor&&S(p,0xF0)>0&&FindPerson(S(p,0xF0))==p&&
        Lookup(kNeighborById,c.nbhd,neighbor)==r&&S(p,0x600)>=g_config.deathAge&&S(r,0x74+2*58)==S(p,0x600)&&
        S(p,0x606)==c.familyId&&S(r,0x74+2*61)==c.familyId&&S(p,0x5CC)==0&&S(p,0x60E)>=0&&S(p,0x60E)<=1&&
        S(r,0x74+2*65)==S(p,0x60E)&&!(S(p,0x614)&1)&&!(S(r,0x74+2*68)&1);
}
static bool OtherLivingHuman(const ClockContext& c,int guid) {
    int n=CountMembers(c);if(n<1||n>64) return false;
    for(int j=0;j<n;++j) {
        Bytes m=Lookup(kMember,c.family,j);if(!m) continue;
        int other=I(m,0);if(!other||other==guid) continue;
        Bytes r=Lookup(kNeighborByGuid,c.nbhd,other);
        if(r&&S(r,0x74+2*61)==c.familyId&&S(r,0x74+2*65)>=0&&S(r,0x74+2*65)<=1&&!(S(r,0x74+2*68)&1)&&S(r,0x74+2*58)>0) return true;
    }
    return false;
}
// Rebuild eligible requests from native age; no persistent queue or extra aging.
// Preserve retry timers for matching identities. Discard entries only when they
// are no longer in the roster / record no longer eligible, not merely away.
static void DiscoverOld(const ClockContext& c) {
    if(!g_autoDeathReady||!config::DiscoverAllowed(g_config.enabled,g_deathArmed)||!HomeContext(c)||LifecycleBlocked(c)) return;
    int n=CountMembers(c);if(n<0||n>64) return;
    for(int j=g_oldCount-1;j>=0;--j) {
        PendingDeath t=g_old[j];int members=0;
        for(int k=0;k<n;++k) {Bytes m=Lookup(kMember,c.family,k);if(m&&I(m,0)==t.guid) ++members;}
        Bytes r=Lookup(kNeighborByGuid,c.nbhd,t.guid);
        if(members!=1||!r||Lookup(kNeighborById,c.nbhd,t.neighbor)!=r||S(r,0x74+2*61)!=c.familyId||S(r,0x74+2*58)<g_config.deathAge||(S(r,0x74+2*68)&1)||S(r,0x74+2*65)<0||S(r,0x74+2*65)>1) {
            g_old[j]=g_old[--g_oldCount];
            g_api->Log("[AgeController] AUTO DEATH DROP guid=%08x reason=record-or-roster-changed",t.guid);
        }
    }
    for(int j=0;j<n;++j) {
        Bytes m=Lookup(kMember,c.family,j);if(!m) continue;
        int guid=I(m,0);if(!guid||IsTracked(c,guid)) continue;
        Bytes p=Lookup(kPersonByGuid,c.module,guid),r=Lookup(kNeighborByGuid,c.nbhd,guid);
        if(!p||!r||S(r,0x74+2*58)<g_config.deathAge) continue;
        short neighbor=S(p,0x5CA);
        if(LiveOld(c,p,r,neighbor)&&!DeathStack(p)) ScheduleOld(c,guid,neighbor,S(p,0x600));
    }
}
static void DeathSample(const ClockContext& c,const char* stage,bool force,bool saveBoundary) {
    if(!g_death.active) return;
    if(!SameContext(c,g_death.context)) {
        g_api->Log("[AgeController] DEATH TRACK #%u end=context-changed",g_death.seq);g_death.active=false;return;
    }
    int minute=GameMinute(c.sim);
    if(minute<g_death.startMinute) {
        g_api->Log("[AgeController] DEATH TRACK #%u end=clock-rewind",g_death.seq);g_death.active=false;return;
    }
    if(!force&&!saveBoundary && minute>=g_death.lastMinute && minute-g_death.lastMinute<1) return;
    g_death.lastMinute=minute;
    Bytes p=reinterpret_cast<DeathLookup>(g_api->exeBase+kPersonByGuid.rva)(c.module,g_death.guid);
    Bytes r=reinterpret_cast<DeathLookup>(g_api->exeBase+kNeighborById.rva)(c.nbhd,g_death.neighbor);
    Bytes rg=reinterpret_cast<DeathLookup>(g_api->exeBase+kNeighborByGuid.rva)(c.nbhd,g_death.guid);
    bool record=r&&r==rg;
    bool live=p&&S(p,0x5CA)==g_death.neighbor;
    int n=reinterpret_cast<DeathCount>(g_api->exeBase+kCount.rva)(c.family), member=-1;
    if(n>=0&&n<=64) {member=0;for(int j=0;j<n;++j) {Bytes m=reinterpret_cast<DeathLookup>(g_api->exeBase+kMember.rva)(c.family,j);if(m&&I(m,0)==g_death.guid) member=1;}}
    bool confirmed=!p&&record&&S(r,0)==g_death.neighbor&&member==0&&S(r,0x74+2*61)==0&&(S(r,0x74+2*68)&1);
    if(saveBoundary&&(!confirmed||g_death.finalized)) return;
    // Prioritize confirmed finalization over any diagnostic timeout. If the
    // old-age BHAV vanished but the Sim is still an intact living candidate,
    // wait five game minutes before releasing the slot for a throttled retry.
    if(!force&&!g_death.finalized&&!confirmed) {
        bool stillRunning=live&&p==g_death.actor&&DeathStack(p);
        bool intact=live&&record&&member==1&&LiveOld(c,p,r,g_death.neighbor);
        if(stillRunning||!intact) g_death.lostSince=-1;
        else if(g_death.lostSince<0) g_death.lostSince=minute;
        if(g_death.automatic&&g_death.lostSince>=0&&minute-g_death.lostSince>=5) {
            for(int j=0;j<g_oldCount;++j) if(g_old[j].guid==g_death.guid) g_old[j].retryAt=minute+60;
            g_api->Log("[AgeController] AUTO DEATH INTERRUPTED guid=%08x retry=60min",g_death.guid);g_death.active=false;return;
        }
        // If a non-auto candidate fails to finalize, stop monitoring after six
        // hours only when the root has left the stack. For automatic partial
        // finalizations retain the slot: do not launch another death blindly.
        if(!g_death.automatic&&!stillRunning&&minute-g_death.startMinute>=360) {
            g_api->Log("[AgeController] DEATH TRACK #%u end=observation-window",g_death.seq);g_death.active=false;return;
        }
    }
    if(force||(!g_death.finalized&&confirmed)||minute-g_death.lastLogMinute>=15) {
    g_death.lastLogMinute=minute;
    if(g_config.verbose||(!g_death.finalized&&confirmed))g_api->Log("[AgeController] DEATH STATE #%u %s day=%d time=%02d:%02d guid=%08x NeighborID=%d live=%d ObjectID=%d age=%d family=%d ghost=%d pd71=%d record=%d recordAge=%d recordFamily=%d recordGhost=%d recordPD71=%d rosterMember=%d rosterCount=%d",g_death.seq,stage,(int)S(c.sim,0x48),(int)S(c.sim,0x10),(int)S(c.sim,0x1A),g_death.guid,(int)g_death.neighbor,(int)live,live?(int)S(p,0xF0):-1,live?(int)S(p,0x600):-1,live?(int)S(p,0x606):-1,live?(int)S(p,0x614):-1,live?(int)S(p,0x58C+2*71):-1,(int)record,record?(int)S(r,0x74+2*58):-1,record?(int)S(r,0x74+2*61):-1,record?(int)S(r,0x74+2*68):-1,record?(int)S(r,0x74+2*71):-1,member,n);
    }
    // Confirm only on a later clock sample or verified native save boundary.
    // Confirm death, not simply disappearance, by both identity lookups and roster.
    if(!force && !g_death.finalized && confirmed) {
        g_death.finalized=true;g_death.finalMinute=minute;
        if(g_deathHouse.active&&g_deathHouse.seq==g_death.seq) g_deathHouse.end=minute+120;
        // No postmortem age write. Keep the existing observation/cooldown
        // window and survivor protection, independent of deceased age.
        if(g_death.automatic) g_api->Log("[AgeController] AUTO DEATH CONFIRMED guid=%08x NeighborID=%d recordGhost=%d rosterMember=%d verified=1; age-policy=native",g_death.guid,(int)g_death.neighbor,(int)S(r,0x74+2*68),member);
        else g_api->Log("[AgeController] NATIVE DEATH CONFIRMED guid=%08x NeighborID=%d verified=1; age-policy=native",g_death.guid,(int)g_death.neighbor);
    } else if(!force && g_death.finalized && minute-g_death.finalMinute>=60) {
        g_api->Log("[AgeController] DEATH TRACK #%u end=post-confirmation-window",g_death.seq);
        g_death.active=false;
    }
}
static void BeginDeath(Bytes self,unsigned tree) {
    ClockContext c={};
    if(!CurrentContext(c)) return;
    Bytes p=PersonPointer(c,self);
    if(!p) {g_api->Log("[AgeController] DEATH CANDIDATE tree=%u actor=%p not a current cXPerson; not tracking",tree,self);return;}
    short id=S(p,0xF0),neighbor=S(p,0x5CA);
    if(g_death.active) {
        if(SameContext(c,g_death.context)&&g_death.neighbor==neighbor&&g_death.actor==self) return;
        g_api->Log("[AgeController] DEATH TRACK #%u other-candidate-not-tracked NeighborID=%d",g_death.seq,(int)neighbor);return;
    }
    int n=reinterpret_cast<DeathCount>(g_api->exeBase+kCount.rva)(c.family),guid=0;
    if(n>=0&&n<=64) for(int j=0;j<n;++j) {
        Bytes m=reinterpret_cast<DeathLookup>(g_api->exeBase+kMember.rva)(c.family,j);
        if(!m) continue;
        int g=I(m,0);if(g&&reinterpret_cast<DeathLookup>(g_api->exeBase+kPersonByGuid.rva)(c.module,g)==p) {guid=g;break;}
    }
    g_api->Log("[AgeController] DEATH CANDIDATE tree=%u ObjectID=%d NeighborID=%d age=%d family=%d gender=%d ghost=%d pd71=%d guid=%08x",tree,(int)id,(int)neighbor,(int)S(p,0x600),(int)S(p,0x606),(int)S(p,0x60E),(int)S(p,0x614),(int)S(p,0x58C+2*71),guid);
    if(!guid||neighbor<=0||id<=0||S(p,0x606)!=c.familyId||S(p,0x60E)<0||S(p,0x60E)>1) return;
    Bytes r=reinterpret_cast<DeathLookup>(g_api->exeBase+kNeighborById.rva)(c.nbhd,neighbor);
    if(!r||r!=reinterpret_cast<DeathLookup>(g_api->exeBase+kNeighborByGuid.rva)(c.nbhd,guid)) return;
    g_death.active=true;g_death.seq=++g_deathSequence;g_death.context=c;g_death.actor=self;g_death.guid=guid;g_death.neighbor=neighbor;g_death.count=0;g_death.startMinute=g_death.lastMinute=g_death.lastLogMinute=GameMinute(c.sim);
    g_death.finalized=false;g_death.finalMinute=0;g_death.lostSince=-1;g_death.automatic=(g_autoDispatchGuid!=0&&g_autoDispatchGuid==guid);
    CaptureLifeScope(g_deathHouse,c,guid,g_death.seq,360,"before-death");
    DeathSample(c,"BEGIN",true);
}
// Native multi-tick gosub; Seasons uses the same method for outfit changes.
// A primitive result of 3 tells the interpreter a subtree was pushed.
typedef bool (__thiscall *GosubFn)(void*,void*,short*,int,bool);
static bool TryAutomaticDeath(void* self,Bytes frame) {
    if(!g_config.enabled||!g_deathArmed||!g_autoDeathReady||!g_oldCount||g_autoDispatchGuid||g_death.active||!frame) return false;
    if(!*reinterpret_cast<const unsigned char*>(g_api->exeBase+0x2C4D5C)) return false;
    Bytes actor=reinterpret_cast<Bytes>(self);
    ClockContext c={};
    if(!CurrentContext(c)||!SameContext(c,g_oldContext)||S(c.sim,0x32)!=0||c.home!=c.lot||c.familyId!=c.globalFamily||LifecycleBlocked(c)) return false;
    if(!PersonPointer(c,actor)) return false;
    int match=-1;
    for(int j=0;j<g_oldCount;++j) if(S(actor,0x5CA)==g_old[j].neighbor) {match=j;break;}
    if(match<0) return false;
    PendingDeath target=g_old[match];
    int now=GameMinute(c.sim);
    if(now<target.retryAt) return false;
    int depth=FrameCount(actor);
    if(depth<1||depth>=64||FrameAt(actor,depth-1)!=frame||!P(frame,0xC)||DeathStack(actor)) return false;
    for(int j=0;j<depth;++j) {Bytes f=FrameAt(actor,j);if(!f||S(f,0)==-1||!P(f,0xC)) return false;}
    if(S(actor,0x63A)!=0||!reinterpret_cast<ClockFn>(g_api->exeBase+kInWorld.rva)(self)) return false;
    if(g_config.protectLastHuman&&!OtherLivingHuman(c,target.guid)) {
        if(g_old[match].waitHour!=now/60) {g_old[match].waitHour=now/60;g_api->Log("[AgeController] AUTO DEATH HOLD guid=%08x reason=last-human pending=%d",target.guid,g_oldCount);}
        return false;
    }
    // Defer until no current positive-priority action or queued interaction.
    if(S(actor,0x5CE)>0 || I(actor,0xA44)!=I(actor,0xA40)) {
        int hour=now/60;
        if(g_old[match].waitHour!=hour) {g_old[match].waitHour=hour;g_api->Log("[AgeController] AUTO DEATH WAIT guid=%08x hour=%d priority=%d queued=%d",target.guid,(int)S(c.sim,0x10),(int)S(actor,0x5CE),(int)(I(actor,0xA44)!=I(actor,0xA40)));}
        return false;
    }
    Bytes p=reinterpret_cast<DeathLookup>(g_api->exeBase+kPersonByGuid.rva)(c.module,target.guid);
    Bytes r=reinterpret_cast<DeathLookup>(g_api->exeBase+kNeighborByGuid.rva)(c.nbhd,target.guid);
    Bytes byId=reinterpret_cast<DeathLookup>(g_api->exeBase+kNeighborById.rva)(c.nbhd,target.neighbor);
    int n=reinterpret_cast<DeathCount>(g_api->exeBase+kCount.rva)(c.family), member=0;
    if(n>=1&&n<=64) for(int j=0;j<n;++j) {Bytes m=reinterpret_cast<DeathLookup>(g_api->exeBase+kMember.rva)(c.family,j);if(m&&I(m,0)==target.guid) ++member;}
    bool ok=p==actor&&r&&r==byId&&member==1&&S(actor,0xF0)>0&&FindPerson(S(actor,0xF0))==actor&&P(actor,0x11C)&&P(P(actor,0x11C),0xC)&&
        S(actor,0x600)==target.age&&target.age>=g_config.deathAge&&S(r,0x74+2*58)==target.age&&S(actor,0x606)==c.familyId&&S(r,0x74+2*61)==c.familyId&&
        S(actor,0x5CC)==0&&S(actor,0x60E)>=0&&S(actor,0x60E)<=1&&S(r,0x74+2*65)==S(actor,0x60E)&&!(S(actor,0x614)&1)&&!(S(r,0x74+2*68)&1)&&
        reinterpret_cast<ClockFn>(g_api->exeBase+kResidential.rva)(const_cast<unsigned char*>(c.sim));
    // Keep the request until the native record confirms death or becomes invalid.
    // Cooldown protects against rejection/partial execution, and the active
    // tracking slot plus DeathStack protect against duplicate accepted calls.
    g_old[match].retryAt=now+60;
    if(!ok) {g_api->Log("[AgeController] AUTO DEATH SKIP guid=%08x reason=preflight retry=60min",target.guid);return false;}
    short params[4]={0,0,0,0};
    g_api->Log("[AgeController] AUTO DEATH DISPATCH guid=%08x NeighborID=%d age=%d tree=393 parent=%u pc=%d depth=%d stackObject=%d",target.guid,(int)target.neighbor,(int)target.age,TreeId(frame),(int)S(frame,2),depth,(int)S(frame,4));
    g_autoDispatchGuid=target.guid;
    bool accepted=reinterpret_cast<GosubFn>(g_api->exeBase+kGosub.rva)(self,self,params,393,false);
    g_autoDispatchGuid=0;
    g_api->Log("[AgeController] AUTO DEATH GOSUB guid=%08x accepted=%d tracked=%d (not death confirmation)",target.guid,(int)accepted,(int)(g_death.active&&g_death.guid==target.guid&&g_death.automatic));
    if(!accepted&&g_death.active&&g_death.guid==target.guid&&g_death.automatic) g_death.active=false;
    return accepted;
}
// v0.6b: explicit local no-op markers in the dedicated clone. Start marker
// runs at Serve node 22, after the age gate. Completion runs at Blow node 78,
// reached only after successful native blow animation and cake state update.
// Never transform from inside the interpreter; wait for its parent interaction
// to unwind, then use the existing request processor.
struct CakeEvent {bool used,complete;unsigned seq;ClockContext context;int guid;short neighbor,object,cakeId;Bytes actor,root,resource;int start;unsigned stable;};
static CakeEvent g_cakes[64];static unsigned g_cakeSeq;
static void DropCake(CakeEvent& e,const char* reason){g_api->Log("[AgeController] CAKE END #%u guid=%08x neighbor=%d completed=%d reason=%s",e.seq,e.guid,(int)e.neighbor,(int)e.complete,reason);e.used=false;}
static void ClearCakeEvents(const char* reason){for(auto& e:g_cakes)if(e.used)DropCake(e,reason);for(auto& e:g_cakeCredits)e.used=false;}
static bool CakeRootPresent(Bytes p,const CakeEvent& e){
    if(p!=e.actor)return false;
    int n=FrameCount(p);for(int j=0;j<n;++j){Bytes f=FrameAt(p,j);if(f==e.root&&TreeId(f)==4103&&P(f,0xc)==e.resource)return true;}
    return false;
}
static bool CakePending(const ClockContext& c,int guid,short neighbor){for(const auto& e:g_cakes)if(e.used&&SameContext(c,e.context)&&e.guid==guid&&e.neighbor==neighbor)return true;return false;}
static bool CakeValidChild(const ClockContext& c,Bytes p,int guid,short neighbor){
    if(!p||!PersonPointer(c,p)||!guid||PersonGuid(p)!=guid)return false;
    Bytes r=Lookup(kNeighborByGuid,c.nbhd,guid);
    return r&&TravelIdentity(c,p,r,guid,neighbor,S(p,0x60e))&&cake::Eligible(S(p,0x600),S(r,0xe8),CachedBaseAge(p))&&S(p,0x63a)==0&&!DeathStack(p)&&!IsTracked(c,guid)&&reinterpret_cast<ClockFn>(g_api->exeBase+kInWorld.rva)(const_cast<unsigned char*>(p));
}
// Local BHAV numbers are not globally unique. Only report rejected marker
// calls when the dedicated cake or a tracked ceremony resource is identified.
// This diagnostic check never gates an accepted start/completion.
static bool CakeRejectContext(const ClockContext& c,Bytes actor,Bytes parent){
    Bytes item=BabyObjectById(c,S(parent,4));
    if(item&&unsigned(PersonGuid(item))==cake::kCakeGuid)return true;
    for(const auto& e:g_cakes)if(e.used&&SameContext(c,e.context)&&e.actor==actor&&e.resource==P(parent,0xc)&&CakeRootPresent(actor,e))return true;
    return false;
}
static unsigned CakeTreeBefore(Bytes actor,unsigned tree){
    if(!g_config.enabled||!g_cakeReady||(tree!=cake::kStart&&tree!=cake::kComplete))return 0;
    ClockContext c={};if(!CurrentContext(c)||!PersonPointer(c,actor))return 0;
    int n=FrameCount(actor);Bytes parent=n?FrameAt(actor,n-1):0;if(!parent)return 0;
    int guid=PersonGuid(actor);short neighbor=S(actor,0x5ca),object=S(actor,0xf0);
    if(tree==cake::kStart){
        short cakeId=S(parent,4);Bytes item=BabyObjectById(c,cakeId);unsigned itemGuid=item?unsigned(PersonGuid(item)):0;
        if(itemGuid!=cake::kCakeGuid)return 0; // unrelated local BHAV 4220
        if(!cake::StartNode(tree,TreeId(parent),S(parent,2),itemGuid)){
            g_api->Log("[AgeController] CAKE START REJECT tree=%u parent=%u pc=%d stack=%d objectGuid=%08x",tree,TreeId(parent),(int)S(parent,2),(int)cakeId,itemGuid);return 0;
        }
        if(!g_seen||!SameContext(c,g_last)||!BabyHome(c)||!CakeValidChild(c,actor,guid,neighbor)){
            g_api->Log("[AgeController] CAKE START REJECT guid=%08x reason=context-or-child",guid);return 0;
        }
        int now=GameMinute(c.sim);bool dailyPending=false;
        if(SameContext(c,g_pendingContext))for(int j=0;j<g_pendingCount;++j)if(g_pending[j].guid==guid&&g_pending[j].neighbor==neighbor)dailyPending=true;
        if(!cake::BeforeCutoff(now)&&!dailyPending){g_api->Log("[AgeController] CAKE START REJECT guid=%08x reason=after-cutoff",guid);return 0;}
        if(CakePending(c,guid,neighbor))return 0;
        for(auto& e:g_cakes)if(!e.used){e={true,false,++g_cakeSeq,c,guid,neighbor,object,cakeId,actor,parent,P(parent,0xc),now,0};
            g_api->Log("[AgeController] CAKE START #%u guid=%08x NeighborID=%d ObjectID=%d cake=%d day=%d minute=%d parent=4103 pc=22",e.seq,guid,(int)neighbor,(int)object,(int)cakeId,now/1440,now%1440);return e.seq;}
        g_api->Log("[AgeController] CAKE START REJECT guid=%08x reason=capacity",guid);return 0;
    }
    if(!cake::CompleteNode(tree,TreeId(parent),S(parent,2))){
        if(CakeRejectContext(c,actor,parent))g_api->Log("[AgeController] CAKE CANDLES REJECT guid=%08x parent=%u pc=%d reason=marker-site",guid,TreeId(parent),(int)S(parent,2));
        return 0;
    }
    for(auto& e:g_cakes)if(e.used&&!e.complete&&SameContext(c,e.context)&&e.guid==guid&&e.neighbor==neighbor&&e.object==object&&CakeRootPresent(actor,e)&&CakeValidChild(c,actor,guid,neighbor)){
        g_api->Log("[AgeController] CAKE CANDLES #%u guid=%08x parent=4153 pc=78",e.seq,guid);return e.seq;
    }
    if(CakeRejectContext(c,actor,parent))g_api->Log("[AgeController] CAKE CANDLES REJECT guid=%08x reason=no-matching-start",guid);
    return 0;
}
static void CakeTreeAfter(unsigned seq,unsigned tree,bool accepted){
    if(!seq)return;
    for(auto& e:g_cakes)if(e.used&&e.seq==seq){
        if(tree==cake::kStart&&!accepted)DropCake(e,"start-push-rejected");
        if(tree==cake::kComplete&&accepted){e.complete=true;g_api->Log("[AgeController] CAKE COMPLETE #%u guid=%08x accepted=1; wait for interaction exit",seq,e.guid);}
        return;
    }
}
static void CakeTick(const ClockContext& c,bool allowAuto){
    if(!g_config.enabled||!g_cakeReady)return;
    for(auto& e:g_cakes)if(e.used){
        if(!SameContext(c,e.context)||!cake::SameDay(e.start,GameMinute(c.sim))||!HomeContext(c)||LifecycleBlocked(c)||g_travel.active){DropCake(e,"context-or-day");continue;}
        Bytes p=Lookup(kPersonByGuid,c.module,e.guid);
        if(!p||!PersonPointer(c,p)||!CakeValidChild(c,p,e.guid,e.neighbor)||S(p,0xf0)!=e.object){DropCake(e,"child-changed");continue;}
        unsigned frames,depth;if(!VectorRange(p,0x10,4,128,frames,depth)){e.stable=0;continue;}
        if(CakeRootPresent(p,e)){e.stable=0;continue;}
        if(!e.complete){DropCake(e,"cancel-before-candles");continue;}
        if(!cake::Dispatch(e.complete,false,allowAuto&&!AppearanceModalActive()&&!BabiesPending()&&BabyHome(c))){e.stable=0;continue;}
        if(++e.stable<2)continue;
        ScheduleChild(c,e.guid,e.neighbor,true);
        g_api->Log("[AgeController] CAKE QUEUE #%u guid=%08x NeighborID=%d source=cake",e.seq,e.guid,(int)e.neighbor);
        DropCake(e,"editor-transition-queued");
    }
}
// Optional diagnostic object, distinct GUID and six inert marker BHAVs.
// A request is captured only from a real actor executing the exact local site,
// accepted by native TreeStart, then consumed outside the BHAV interpreter.
static bool g_diagReady;
struct DiagRequest {ClockContext context;int guid;short neighbor,object,item;int op,minute;Bytes root,resource;};
static DiagRequest g_diagQueue[16];static unsigned g_diagHead,g_diagCount;
static void ClearDiagnostics(const char* reason){if(g_diagCount)g_api->Log("[AgeController] DIAG DROP count=%u reason=%s",g_diagCount,reason);g_diagHead=g_diagCount=0;}
static bool DiagCapture(Bytes actor,unsigned tree,DiagRequest& e){
    if(!g_diagReady||!diagnostic::Marker(tree))return false;
    ClockContext c={};if(!CurrentContext(c)||!PersonPointer(c,actor))return false;
    int n=FrameCount(actor);Bytes parent=n?FrameAt(actor,n-1):0;if(!parent)return false;
    short item=S(parent,4);Bytes obj=BabyObjectById(c,item);
    if(!obj||!diagnostic::Site(tree,TreeId(parent),S(parent,2),unsigned(PersonGuid(obj))))return false;
    if(!g_seen||!SameContext(c,g_last)||!BabyHome(c)||!P(parent,0xc)||AppearanceModalActive()){g_api->Log("[AgeController] DIAG CAPTURE REJECT reason=context");return false;}
    typedef Bytes (__thiscall *SelectedFn)(Bytes);
    if(reinterpret_cast<SelectedFn>(g_api->exeBase+kSelectedPerson.rva)(c.module)!=actor){g_api->Log("[AgeController] DIAG CAPTURE REJECT reason=not-selected");return false;}
    int guid=PersonGuid(actor);short neighbor=S(actor,0x5ca);
    Bytes r=Lookup(kNeighborByGuid,c.nbhd,guid);
    if(!guid||!r||!TravelIdentity(c,actor,r,guid,neighbor,S(actor,0x60e))||S(actor,0x63a)||DeathStack(actor)||IsTracked(c,guid)){g_api->Log("[AgeController] DIAG CAPTURE REJECT reason=identity guid=%08x",guid);return false;}
    e={c,guid,neighbor,S(actor,0xf0),item,int(tree-diagnostic::kMarker),GameMinute(c.sim),parent,P(parent,0xc)};
    return true;
}
static void DiagEnqueue(const DiagRequest& e){
    if(g_diagCount>=16){g_api->Log("[AgeController] DIAG DROP reason=capacity");return;}
    g_diagQueue[(g_diagHead+g_diagCount)%16]=e;++g_diagCount;
    g_api->Log("[AgeController] DIAG QUEUE guid=%08x NeighborID=%d ObjectID=%d op=%d",e.guid,(int)e.neighbor,(int)e.object,e.op);
}
// 0x4749b7: ECX=TreeSim, three stack arguments (behavior, params, tree ID), ret 12, AL.
typedef bool (__thiscall *TreeStartFn)(void*,void*,void*,int);
static bool __fastcall HookTreeStart(void* self,void*,void* behavior,void* params,int treeArg) {
    Bytes actor=reinterpret_cast<Bytes>(self);
    unsigned tree=static_cast<unsigned short>(treeArg)&0x7FFFu;
    bool root=g_deathReady&&tree==393;
    if(root) BeginDeath(actor,tree);
    bool scoped=g_deathReady&&g_death.active&&g_death.actor==actor&&(root||DeathStack(actor));
    int n=scoped?FrameCount(actor):0;
    Bytes parent=n?FrameAt(actor,n-1):0;
    unsigned parentTree=TreeId(parent);int pc=parent?S(parent,2):-1,stackId=parent?S(parent,4):-1;
    bool emit=scoped&&root&&TraceOnce(0x80000000u^(tree*2654435761u)^(parentTree<<12)^static_cast<unsigned>(pc));
    if(emit&&g_config.verbose) g_api->Log("[AgeController] DEATH BHAV ENTER #%u tree=%u parent=%u pc=%d stackObject=%d actor=%p depth=%d behavior=%p params=%p parentResource=%p rawTree=0x%04x",g_death.seq,tree,parentTree,pc,stackId,self,n,behavior,params,parent?P(parent,0xC):0,(unsigned)(static_cast<unsigned short>(treeArg)));
    unsigned babySeq=0;
    if(g_babyReady&&baby::BirthTree(tree)){
        ClockContext c={};
        if(CurrentContext(c))for(const auto& e:g_babies){
            if(e.used&&SameContext(e.context,c)&&BabyObjectById(c,e.cradleId)==actor&&PersonGuid(actor)==e.cradleGuid){babySeq=e.seq;break;}
        }
    }
    if(babySeq)g_api->Log("[AgeController] BABY BHAV ENTER #%u tree=%u",babySeq,tree);
    unsigned cakeSeq=CakeTreeBefore(actor,tree);
    DiagRequest diagnosticRequest={};bool diagnosticCaptured=DiagCapture(actor,tree,diagnosticRequest);
    bool result=reinterpret_cast<TreeStartFn>(g_treeTrampoline)(self,behavior,params,treeArg);
    CakeTreeAfter(cakeSeq,tree,result);
    if(diagnosticCaptured&&result)DiagEnqueue(diagnosticRequest);
    if(babySeq){
        g_api->Log("[AgeController] BABY BHAV PUSH #%u tree=%u accepted=%d",babySeq,tree,(int)result);
        if(result)for(auto& e:g_babies)if(e.used&&e.seq==babySeq){
            if(tree==4123)e.pupate=true;
            if(tree==4111)e.dna=true;
            break;
        }
    }
    // Do not dereference self, parent, or behavior after the original call.
    if(emit&&(g_config.verbose||!result)) g_api->Log("[AgeController] DEATH BHAV PUSH tree=%u accepted=%d (not death confirmation)",tree,(int)result);
    return result;
}
// cXPerson vtable slot 0 (0x667378) -> 0x45cd1f, primitive(frame,node), ret 8.
// Only observe already-resolved nodes; no extra BHAV/resource lookup.
typedef int (__thiscall *PersonPrimitiveFn)(void*,Bytes,Bytes);
static int __fastcall HookPersonPrimitive(void* self,void*,Bytes frame,Bytes node) {
    bool scoped=g_deathReady&&g_death.active&&g_death.actor==reinterpret_cast<Bytes>(self)&&frame&&node&&S(reinterpret_cast<Bytes>(self),0x5CA)==g_death.neighbor;
    unsigned tree=0,opcode=0;int pc=0;bool emit=false;
    if(scoped) {
        tree=TreeId(frame);pc=S(frame,2);
        if(DeathRoot(tree)) {
            opcode=static_cast<unsigned short>(S(node,0))&0x7FFFu;
            unsigned key=(tree*2654435761u)^(static_cast<unsigned>(pc)*16777619u)^opcode;
            emit=TraceOnce(key);
            if(emit&&g_config.verbose) g_api->Log("[AgeController] DEATH PRIMITIVE #%u tree=%u pc=%d opcode=0x%04x stackObject=%d operands=%02x %02x %02x %02x %02x %02x %02x %02x",g_death.seq,tree,pc,opcode,(int)S(frame,4),(unsigned)node[4],(unsigned)node[5],(unsigned)node[6],(unsigned)node[7],(unsigned)node[8],(unsigned)node[9],(unsigned)node[10],(unsigned)node[11]);
        }
    }
    bool autoOpportunity=g_autoDeathReady&&g_oldCount&&!g_death.active&&frame&&node&&
        S(node,0)==0&&_ReturnAddress()==reinterpret_cast<void*>(g_api->exeBase+0x74E09);
    unsigned sequence=g_death.seq;
    int result=reinterpret_cast<PersonPrimitiveFn>(g_primitiveTrampoline)(self,frame,node);
    if(emit) {
        if(g_config.verbose)g_api->Log("[AgeController] DEATH PRIMITIVE RETURN tree=%u pc=%d opcode=0x%04x result=%d",tree,pc,opcode,result);
        if(tree==393&&g_death.active&&g_death.seq==sequence) {
            ClockContext c={};
            if(CurrentContext(c)&&SameContext(c,g_death.context)) DeathSample(c,"AFTER-393-PRIMITIVE",true);
        }
    }
    if(autoOpportunity&&result==2&&TryAutomaticDeath(self,frame)) return 3;
    return result;
}

// Dialog ABI matches Visit Lots and Seasons CC: thiscall, 4 stack arguments, ret 16.
static const OrigSig kMessageDialog={0xF6994,16,{0xB8,0xCC,0x5E,0x65,0,0xE8,0x86,0xE2,0x13,0,0x83,0xEC,0x18,0x56,0x57,0xFF},0};
// Outer simulator pump, only direct caller 0x4D1C52. The caller sets its
// native reentry byte at view+0x118 before the call and clears it after.
// This is outside the inner clock and BHAV interpreter calls.
static const OrigSig kSimPump={0x6DAF2,16,{0x83,0xEC,0x1C,0x53,0x55,0x56,0x57,0x8B,0xF1,0xE8,0xBC,0x99,0xF9,0xFF,0x3C,0x01},0};
static const OrigSig kSimPumpSite={0xD1C47,16,{0xC6,0x06,0x01,0xA1,0x6C,0x48,0x6E,0,0x8B,0x48,0x1C,0xE8,0x9B,0xBE,0xF9,0xFF},0};
static void* g_simPumpTrampoline;
static bool g_noticeReady,g_noticeShowing;
struct NoticeEntry {int guid;short neighbor;short kind;};
struct NoticeBatch {ClockContext context;int queued,count;NoticeEntry entries[64];};
static NoticeBatch g_notices;
static void ClearNotices(const char* reason) {
    if(g_notices.count) g_api->Log("[AgeController] NOTICE DROP count=%d reason=%s",g_notices.count,reason);
    g_notices.count=0;
}
static void QueueNotice(const ClockContext& c,int guid,short neighbor,int kind) {
    if((kind==1&&!g_config.birthday)||(kind==2&&!g_config.oldAge))return;
    if(!g_noticeReady||g_noticeShowing||!guid||neighbor<=0||(kind!=1&&kind!=2)) return;
    int now=GameMinute(c.sim);
    if(g_notices.count&&(!SameContext(c,g_notices.context)||g_notices.queued!=now)) ClearNotices("new-batch");
    if(!g_notices.count) {g_notices.context=c;g_notices.queued=now;}
    for(int j=0;j<g_notices.count;++j) if(g_notices.entries[j].guid==guid) return;
    if(g_notices.count>=64) return;
    NoticeEntry& e=g_notices.entries[g_notices.count++];e.guid=guid;e.neighbor=neighbor;e.kind=static_cast<short>(kind);
    g_api->Log("[AgeController] NOTICE QUEUE guid=%08x NeighborID=%d kind=%s day=%d",guid,(int)neighbor,kind==1?"birthday":"old-age",(int)S(c.sim,0x48));
}
// Fixed-size ASCII/Windows-1250 buffer; no CRT or external files.
static void AppendNotice(char* out,int& n,const char* s) {
    while(*s&&n<511) out[n++]=*s++;
    out[n]=0;
}
static void AppendCount(char* out,int& n,int value) {
    char digits[4];int k=0;
    do {digits[k++]=static_cast<char>('0'+value%10);value/=10;} while(value&&k<3);
    while(k&&n<511) out[n++]=digits[--k];out[n]=0;
}
static void FlushNotices() {
    if(!g_noticeReady||g_noticeShowing||!g_notices.count) return;
    ClockContext c={};Bytes app=AppPointer();
    if(!CurrentContext(c)||!app||!SameContext(c,g_notices.context)) {ClearNotices("context-changed");return;}
    if(!NoticeWindow(g_notices.queued,GameMinute(c.sim),true,HomeContext(c),LifecycleBlocked(c)||g_travel.active,app[0x130]!=0)) {ClearNotices("window-or-travel");return;}
    int birthdays=0,old=0;
    for(int j=0;j<g_notices.count;++j) {
        const NoticeEntry& e=g_notices.entries[j];
        Bytes p=Lookup(kPersonByGuid,c.module,e.guid),r=Lookup(kNeighborByGuid,c.nbhd,e.guid);
        if(!p||!r||!PersonPointer(c,p)||!TravelIdentity(c,p,r,e.guid,e.neighbor,S(p,0x60E))||DeathStack(p)||IsTracked(c,e.guid)) continue;
        int expected=e.kind==1?17:g_config.deathAge-1;
        if(S(p,0x600)!=expected||S(r,0x74+2*58)!=expected) continue;
        if(e.kind==1) ++birthdays;else ++old;
    }
    // Consume before opening a modal dialog; never retain engine pointers for
    // use after the dialog. No reemit on save/load unless the age edge replays.
    g_notices.count=0;
    if(!birthdays&&!old) return;
    Bytes settings=SettingsPointer();const auto& loc=locale::Select(settings?settings[0x64]:0);
    char message[512];int n=0;message[0]=0;
    if(birthdays) {
        AppendNotice(message,n,loc.text[locale::BirthdayPrefix]);AppendCount(message,n,birthdays);
        AppendNotice(message,n,loc.text[locale::BirthdayDetail]);
    }
    if(old) {
        if(birthdays) AppendNotice(message,n,"\r\n\r\n");
        AppendNotice(message,n,loc.text[locale::OldPrefix]);AppendCount(message,n,g_config.deathAge-1);AppendNotice(message,n,loc.text[locale::OldSeparator]);AppendCount(message,n,old);
        AppendNotice(message,n,loc.text[locale::OldDetail]);
    }
    typedef int (__thiscall *MessageFn)(Bytes,const char*,const char*,unsigned long,bool);
    g_noticeShowing=true;
    g_api->Log("[AgeController] NOTICE SHOW birthdays=%d old=%d day=%d time=%02d:%02d",birthdays,old,(int)S(c.sim,0x48),(int)S(c.sim,0x10),(int)S(c.sim,0x1A));
    int result=reinterpret_cast<MessageFn>(g_api->exeBase+kMessageDialog.rva)(app,message,loc.text[locale::CycleTitle],0,false);
    g_noticeShowing=false;
    g_api->Log("[AgeController] NOTICE END result=%d",result);
}
static void DiagPop(){if(g_diagCount){g_diagHead=(g_diagHead+1)%16;--g_diagCount;}}
static void AppendDiagnosticNumber(char* out,int& n,int value){
    if(value<0){AppendNotice(out,n,"-");value=-value;}
    char digits[12];int k=0;do{digits[k++]=char('0'+value%10);value/=10;}while(value&&k<11);
    while(k&&n<511)out[n++]=digits[--k];out[n]=0;
}
static void DiagShow(Bytes app,int live,const char* status){
    Bytes settings=SettingsPointer();const auto& loc=locale::Select(settings?settings[0x64]:0);
    char text[512];int n=0;text[0]=0;
    AppendNotice(text,n,loc.text[locale::AgePrefix]);AppendDiagnosticNumber(text,n,live);
    AppendNotice(text,n,loc.text[locale::AgeSuffix]);
    if(status){AppendNotice(text,n,"\r\n\r\n");AppendNotice(text,n,status);}
    typedef int (__thiscall *MessageFn)(Bytes,const char*,const char*,unsigned long,bool);
    g_noticeShowing=true;
    reinterpret_cast<MessageFn>(g_api->exeBase+kMessageDialog.rva)(app,text,loc.text[locale::DiagnosticTitle],0,false);
    g_noticeShowing=false;
}
static void DiagnosticTick(void* self,bool allowAuto){
    if(!g_diagReady||!g_diagCount)return;
    ClockContext c={};if(!CurrentContext(c)||c.sim!=self){ClearDiagnostics("outer-context-unavailable");return;}
    DiagRequest e=g_diagQueue[g_diagHead];
    if(!SameContext(c,e.context)||!diagnostic::Fresh(e.minute,GameMinute(c.sim))){DiagPop();g_api->Log("[AgeController] DIAG DROP guid=%08x reason=context-or-time",e.guid);return;}
    if(!allowAuto||AppearanceModalActive()||!BabyHome(c))return;
    Bytes p=Lookup(kPersonByGuid,c.module,e.guid),r=Lookup(kNeighborByGuid,c.nbhd,e.guid),item=BabyObjectById(c,e.item);
    if(!p||!r||!PersonPointer(c,p)||!TravelIdentity(c,p,r,e.guid,e.neighbor,S(p,0x60e))||S(p,0xf0)!=e.object||S(p,0x63a)||DeathStack(p)||IsTracked(c,e.guid)||!item||unsigned(PersonGuid(item))!=diagnostic::kGuid||!reinterpret_cast<ClockFn>(g_api->exeBase+kInWorld.rva)(const_cast<unsigned char*>(p))){DiagPop();g_api->Log("[AgeController] DIAG DROP guid=%08x reason=identity",e.guid);return;}
    unsigned b,n;if(!VectorRange(p,0x10,4,128,b,n))return;
    for(unsigned j=0;j<n;++j){Bytes f=FrameAt(p,j);if(!f)return;if(P(f,0xc)==e.resource&&(TreeId(f)==diagnostic::Action(unsigned(e.op))||TreeId(f)==diagnostic::kMarker+unsigned(e.op)))return;}
    // Do not touch a Sim while a lifecycle guard might restore its old age.
    bool lifecycleBusy=BabiesPending()||HasLifeScopes()||g_transitionHouse.active||CakePending(c,e.guid,e.neighbor);
    if(SameContext(c,g_pendingContext))for(int j=0;j<g_pendingCount;++j)if(g_pending[j].guid==e.guid)lifecycleBusy=true;
    if(SameContext(c,g_oldContext))for(int j=0;j<g_oldCount;++j)if(g_old[j].guid==e.guid)lifecycleBusy=true;
    DiagPop();
    int live=S(p,0x600),record=S(r,0xe8),base=CachedBaseAge(p),day=S(c.sim,0x48);
    Bytes inv=0;int index,markerDay;int token=CakeToken(c,e.guid,e.neighbor,inv,index,markerDay);
    bool credit=token<0||(token==1&&markerDay>=day);
    for(const auto& z:g_cakeCredits)if(z.used&&SameContext(c,z.context)&&z.guid==e.guid&&z.neighbor==e.neighbor&&z.day==day)credit=true;
    int target=diagnostic::Target(e.op,live,record,base,credit,g_config.deathAge);
    if(lifecycleBusy&&e.op!=diagnostic::Read)target=-1;
    Bytes settings=SettingsPointer();const auto& loc=locale::Select(settings?settings[0x64]:0);const char* status=0;
    if(e.op==diagnostic::Read){g_api->Log("[AgeController] DIAG READ guid=%08x NeighborID=%d active=%d record=%d base=%d",e.guid,(int)e.neighbor,live,record,base);}
    else if(target<0){
        status=lifecycleBusy?(loc.text[locale::LifecycleBusy]):(loc.text[locale::EditBlocked]);
        g_api->Log("[AgeController] DIAG REJECT guid=%08x op=%d active=%d record=%d base=%d credit=%d lifecycle=%d",e.guid,e.op,live,record,base,(int)credit,(int)lifecycleBusy);
    }else{
        // Both fields are native persistent PersonData[58]. No STR change,
        // no simulated age edge, no forced save, no transformation here.
        volatile short* a=reinterpret_cast<volatile short*>(const_cast<unsigned char*>(p)+0x600);
        volatile short* bAge=reinterpret_cast<volatile short*>(const_cast<unsigned char*>(r)+0xe8);
        if(e.op!=diagnostic::Sync)*a=short(target);
        *bAge=short(target);
        bool verified=*a==target&&*bAge==target;
        g_api->Log("[AgeController] DIAG %s guid=%08x NeighborID=%d op=%d active=%d->%d record=%d->%d base=%d verified=%d",e.op==diagnostic::Sync?"SYNC":"WRITE",e.guid,(int)e.neighbor,e.op,live,(int)*a,record,(int)*bAge,base,(int)verified);
        live=*a;record=*bAge;
        if(!verified)status=loc.text[locale::VerificationFailed];
    }
    Bytes app=AppPointer();if(app)DiagShow(app,live,status);
}
typedef void (__thiscall *SimPumpFn)(void*);
static void __fastcall HookSimPump(void* self,void*) {
    // Native view guards reentry. Our guard also prevents a nested sim pump
    // while the modal message is open, including other hypothetical callers.
    if(g_noticeShowing) return;
    const bool outer=reinterpret_cast<unsigned>(_ReturnAddress())==0x4d1c57;
    reinterpret_cast<SimPumpFn>(g_simPumpTrampoline)(self);
    if(!AppearanceModalActive()) FlushNotices();
    ClockContext c={};
    bool allowAuto=outer&&!g_noticeShowing&&!g_inQueue&&!g_activeSequence&&!g_death.active&&!g_travel.active&&CurrentContext(c)&&c.sim==self&&HomeContext(c)&&!LifecycleBlocked(c);
    if(outer){
        ClockContext birth={};
        if(CurrentContext(birth)&&birth.sim==self){BabyTick(birth,allowAuto);CakeTick(birth,allowAuto);}
        else {ClearBabies("outer-context-unavailable");ClearCakeEvents("outer-context-unavailable");}
    }
    AppearanceAfterPump(self,outer,allowAuto,!BabiesPending());
    if(outer)DiagnosticTick(self,allowAuto);
}

static bool __fastcall HookClock(void* self,void*) {
    Bytes sim=reinterpret_cast<Bytes>(self);
    int beforeDay=S(sim,0x48),beforeHour=S(sim,0x10),beforeMinute=S(sim,0x1A);
    ClockContext beforeContext={};bool beforeValid=ReadContext(sim,beforeContext);
    bool result=reinterpret_cast<ClockFn>(g_clockTrampoline)(self);
    if(g_travelReady) ProbePublicTrip();
    ClockContext c={};
    if(!ReadContext(sim,c)) {ClearNotices("context-unavailable");ClearLifeGuards();g_seen=false;g_deathArmed=false;g_lastDiscovery=-1;g_lastAgedDay=-1;ClearPending("context-unavailable");ClearOld("context-unavailable");if(g_death.active) {g_api->Log("[AgeController] DEATH TRACK #%u end=context-unavailable",g_death.seq);g_death.active=false;}return result;}
    int day=S(sim,0x48),hour=S(sim,0x10),minute=S(sim,0x1A);
    if(day<0||hour<0||hour>23||minute<0||minute>59) {g_deathArmed=false;ClearOld("invalid-clock");ClearPending("invalid-clock");ClearNotices("invalid-clock");g_seen=false;return result;}
    // Preserve the cutoff for a verified explicit home return if the native
    // home clock rewinds within the departure day. Do not retain it across
    // unrelated loads (replaying a genuinely unsaved pre-18 state is valid).
    bool returnedAfterCutoff=g_travel.active&&g_travel.accepted&&g_travel.returning&&
        c.nbhd==g_travel.nbhd&&c.familyId==g_travel.family&&c.lot==g_travel.home&&
        HomeContext(c)&&ReturnedAfterCutoff(g_travel.departMinute,day);
    bool travelFixed=TravelReturnTick(c);
    if(travelFixed) {g_seen=false;g_lastDiscovery=-1;}
    if(g_oldCount && !SameContext(c,g_oldContext)) ClearOld("context-changed");
    bool changed=!g_seen||!SameContext(c,g_last);
    if(changed) {g_deathArmed=false;ClearNotices("context-changed");g_lastAgedDay=-1;InspectHomeSnapshots(c);}
    if(returnedAfterCutoff&&g_lastAgedDay<day) {
        g_lastAgedDay=day;
        g_api->Log("[AgeController] AGING RETURN CUTOFF day=%d hour=18 reason=departure-at-or-after-cutoff",day);
    }
    if(g_pendingCount && !SameContext(c,g_pendingContext)) ClearPending("context-changed");
    bool midnight=result && day==beforeDay+1 && beforeHour==23 && beforeMinute==59 && hour==0 && minute==0;
    // Require continuity from previous observed tick; no catch-up on lot load or clock jumps.
    if(g_seen&&(!SameContext(c,g_last)||GameMinute(sim)<g_lastDay*1440+g_lastHour*60+g_lastMinute)) ClearLifeGuards();
    LifeClock(c);
    bool agingEdge=AgingEdge(result,beforeDay,beforeHour,beforeMinute,day,hour,minute);
    bool continuous=beforeValid&&SameContext(c,beforeContext)&&!changed&&g_lastDay==beforeDay&&g_lastHour==beforeHour&&g_lastMinute==beforeMinute;
    if(agingEdge){g_deathHouse.active=false;for(auto& e:g_babies)e.life.active=false;} // Retire living snapshot at the aging boundary, not midnight.
    bool jump=!changed && day!=g_lastDay && !midnight;
    if(changed||midnight||agingEdge||jump||hour!=g_lastHour) {
        bool residential=reinterpret_cast<ClockFn>(g_api->exeBase+kResidential.rva)(self);
        if(g_config.verbose||changed||midnight||agingEdge||jump)g_api->Log("[AgeController] CLOCK %s day=%d time=%02d:%02d before=%d/%02d:%02d result=%d lot=%d home=%d family=%d globalFamily=%d residential=%d pausedFlag=%d",changed?"BASELINE":agingEdge?"AGING_EDGE":midnight?"MIDNIGHT":jump?"DAY_JUMP":"HOUR",day,hour,minute,beforeDay,beforeHour,beforeMinute,(int)result,c.lot,c.home,c.familyId,c.globalFamily,(int)residential,(int)S(sim,0x32));
        bool blocked=LifecycleBlocked(c);
        if(blocked&&(changed||midnight||agingEdge)) g_api->Log("[AgeController] VISIT LIFECYCLE HOLD lot=%d family=%d tripFamily=%d",c.lot,c.familyId,g_travel.active?g_travel.family:0);
        bool ageHome=g_config.enabled&&AgingDue(agingEdge,continuous,residential&&c.home==c.lot&&c.familyId==c.globalFamily,blocked,day,g_lastAgedDay);
        if(agingEdge) g_api->Log("[AgeController] AGING DECISION day=%d hour=18 continuous=%d blocked=%d applied=%d lastDay=%d",day,(int)continuous,(int)blocked,(int)ageHome,g_lastAgedDay);
        if(ageHome) {g_lastAgedDay=day;g_deathArmed=true;}
        if(changed||midnight||agingEdge||jump||(hour==kAgingHour+1 && g_lastHour!=kAgingHour+1)||(hour==1 && g_lastHour!=1)) Roster(c,residential,ageHome);
    }
    if(g_deathReady&&g_death.active) DeathSample(c,"CLOCK",false);
    int now=GameMinute(sim);
    if(changed||now<g_lastDiscovery||g_lastDiscovery<0||now-g_lastDiscovery>=5) {
        if(now<g_lastDiscovery) {g_deathArmed=false;ClearOld("clock-rewind");ClearPending("clock-rewind");}
        DiscoverOld(c);g_lastDiscovery=now;
    }
    g_last=c;g_lastDay=day;g_lastHour=hour;g_lastMinute=minute;g_seen=true;
    return result;
}

// The native caller executes this immediately after the simulation step, when
// engine conditions allow queue processing. Submit one request only when the
// native list is empty; never run the transformation directly in HookClock.
typedef void (__thiscall *ProcessQueueFn)(void*);
typedef void (__thiscall *EnqueueFn)(void*,NativeRequest*);
typedef bool (__thiscall *PollFn)(void*,int,NativeRequest*);
static void __fastcall HookQueue(void* self,void*) {
    ProcessQueueFn original=reinterpret_cast<ProcessQueueFn>(g_queueTrampoline);
    if(!g_config.enabled || g_inQueue || !g_pendingCount) {original(self);return;}
    Bytes sim=reinterpret_cast<Bytes>(self);
    ClockContext c={};
    if(!ReadContext(sim,c)||!SameContext(c,g_pendingContext)||c.home!=c.lot||c.familyId!=c.globalFamily||LifecycleBlocked(c)) {
        ClearPending("queue-context-changed");original(self);return;
    }
    if(S(sim,0x32)!=0) {original(self);return;}
    Bytes sentinel=P(sim,0x1A4);
    if(!sentinel||P(sentinel,0)!=sentinel||P(sentinel,4)!=sentinel) {original(self);return;}
    typedef Bytes (__thiscall *LookupFn)(Bytes,int);
    int selected=-1;
    for(int j=g_pendingCount-1;j>=0;--j) {
        PendingChild t=g_pending[j];
        Bytes p=Lookup(kPersonByGuid,c.module,t.guid),r=Lookup(kNeighborByGuid,c.nbhd,t.guid);
        if(!r||Lookup(kNeighborById,c.nbhd,t.neighbor)!=r||S(r,0x74+2*58)!=17||S(r,0x74+2*61)!=c.familyId||(S(r,0x74+2*68)&1)) {
            g_pending[j]=g_pending[--g_pendingCount];g_api->Log("[AgeController] BIRTHDAY DROP guid=%08x reason=record-changed",t.guid);continue;
        }
        if(!p||S(p,0x63A)!=0) {
            int hour=GameMinute(sim)/60;
            if(g_pending[j].waitHour!=hour) {g_pending[j].waitHour=hour;g_api->Log("[AgeController] BIRTHDAY WAIT guid=%08x reason=away-or-not-instantiated",t.guid);}
            continue;
        }
        if(CakePending(c,t.guid,t.neighbor))continue;
        if(t.cake&&(!BabyHome(c)||AppearanceModalActive()||BabiesPending()))continue;
        selected=j;break;
    }
    if(selected<0) {original(self);return;}
    PendingChild child=g_pending[selected];g_pending[selected]=g_pending[--g_pendingCount];
    Bytes p=reinterpret_cast<LookupFn>(g_api->exeBase+kPersonByGuid.rva)(c.module,child.guid);
    Bytes r=reinterpret_cast<LookupFn>(g_api->exeBase+kNeighborByGuid.rva)(c.nbhd,child.guid);
    Bytes byId=reinterpret_cast<LookupFn>(g_api->exeBase+kNeighborById.rva)(c.nbhd,child.neighbor);
    bool residential=reinterpret_cast<ClockFn>(g_api->exeBase+kResidential.rva)(self);
    int n=CountMembers(c), member=0;
    if(n>=1&&n<=64) for(int j=0;j<n;++j) {Bytes m=Lookup(kMember,c.family,j);if(m&&I(m,0)==child.guid) ++member;}
    if(member!=1||!p||!r||r!=byId||!P(r,8)||!residential||S(p,0xF0)<=0||FindPerson(S(p,0xF0))!=p||S(p,0x5CA)!=child.neighbor||S(p,0x600)!=17||S(r,0x74+2*58)!=17||S(p,0x606)!=c.familyId||S(r,0x74+2*61)!=c.familyId||S(p,0x5CC)!=0||S(p,0x60E)<0||S(p,0x60E)>1||S(r,0x74+2*65)!=S(p,0x60E)||(S(p,0x614)&1)||(S(r,0x74+2*68)&1)||S(p,0x63A)!=0) {
        g_api->Log("[AgeController] BIRTHDAY SKIP guid=%08x NeighborID=%d reason=preflight",child.guid,(int)child.neighbor);original(self);return;
    }
    int cakeDay=S(sim,0x48);bool earlyCake=child.cake&&cake::BeforeCutoff(GameMinute(sim));
    if(child.cake&&!CakeValidChild(c,p,child.guid,child.neighbor)){g_api->Log("[AgeController] CAKE DISPATCH SKIP guid=%08x reason=preflight",child.guid);original(self);return;}
    if(earlyCake){
        bool marked=CakeStoreToken(c,child.guid,child.neighbor,cakeDay);
        g_api->Log("[AgeController] CAKE CREDIT STORE guid=%08x NeighborID=%d day=%d verified=%d",child.guid,(int)child.neighbor,cakeDay,(int)marked);
        if(!marked){g_api->Log("[AgeController] CAKE DISPATCH SKIP guid=%08x reason=credit-unavailable; clock fallback",child.guid);original(self);return;}
    }
    // Synthetic requester -1 is not a valid live ObjectID. The processor uses
    // only target and operation; Poll removes our completed request by key.
    NativeRequest request={};request.requester=-1;request.target=S(p,0xF0);request.operation=0;
    g_api->Log("[AgeController] BIRTHDAY ENQUEUE guid=%08x NeighborID=%d target=%d requester=%d source=%s",child.guid,(int)child.neighbor,(int)request.target,(int)request.requester,child.cake?"cake":"clock");
    g_inQueue=true;
    reinterpret_cast<EnqueueFn>(g_api->exeBase+kEnqueue.rva)(self,&request);
    original(self);
    NativeRequest reply={};
    ClockContext afterContext={};
    bool sameContext=ReadContext(sim,afterContext)&&SameContext(c,afterContext);
    bool received=sameContext&&reinterpret_cast<PollFn>(g_api->exeBase+kPoll.rva)(self,-1,&reply);
    g_inQueue=false;
    SimSnapshot after={};
    bool found=received&&reply.status==2&&sameContext&&Snapshot(g_sequence,"AUTO POST",reply.output,&after);
    bool verified=found&&after.neighbor==child.neighbor&&after.family==c.familyId&&after.age==18;
    g_api->Log("[AgeController] BIRTHDAY RESULT guid=%08x received=%d status=%d output=%d verified=%d",child.guid,(int)received,reply.status,(int)reply.output,(int)verified);
    if(earlyCake&&sameContext){
        Bytes live=Lookup(kPersonByGuid,c.module,child.guid),record=Lookup(kNeighborByGuid,c.nbhd,child.guid);
        if(verified&&live&&record&&PersonPointer(c,live)&&TravelIdentity(c,live,record,child.guid,child.neighbor,S(live,0x60e))&&cake::SkipDaily(S(live,0x600),S(record,0xe8),CachedBaseAge(live),cakeDay,cakeDay)){
            CakeRememberCredit(c,child.guid,child.neighbor,cakeDay);
            bool retained=CakeStoreToken(c,child.guid,child.neighbor,cakeDay);
            g_api->Log("[AgeController] CAKE CREDIT RETAIN guid=%08x day=%d verified=%d; memory fallback=1",child.guid,cakeDay,(int)retained);
        }else if(live&&record&&PersonPointer(c,live)&&TravelIdentity(c,live,record,child.guid,child.neighbor,S(live,0x60e))&&S(live,0x600)==17&&S(record,0xe8)==17){
            bool removed=CakeRemoveToken(c,child.guid,child.neighbor,cakeDay);g_api->Log("[AgeController] CAKE CREDIT ROLLBACK guid=%08x verified=%d",child.guid,(int)removed);
        }
    }
    if(!verified) ClearPending("unverified-transition");
    else {
        Bytes live=Lookup(kPersonByGuid,c.module,child.guid),record=Lookup(kNeighborByGuid,c.nbhd,child.guid);
        bool target=live&&record&&PersonPointer(c,live)&&S(live,0xF0)==reply.output&&TravelIdentity(c,live,record,child.guid,child.neighbor,S(live,0x60e))&&S(live,0x600)==18&&S(record,0xe8)==18&&CachedBaseAge(live)==18;
        if(target) AppearanceQueueBirthday(child.guid,child.neighbor,reply.output);
        else g_api->Log("[AgeController] BIRTHDAY EDIT SKIP guid=%08x reason=post-identity-or-age",child.guid);
    }
}

static bool Check(const SimsLoaderApi* api,const char* name,const OrigSig* sig)
{
    char why[160]; why[0]=0;
    if (!api->SigCheck(sig,why,sizeof why)) {
        api->Log("[AgeController] %s @ 0x%08x: MISMATCH (%s)",name,api->exeBase+sig->rva,why); return false;
    }
    if(g_config.verbose)api->Log("[AgeController] %s @ 0x%08x: OK",name,api->exeBase+sig->rva); return true;
}
extern "C" __declspec(dllexport) int __cdecl SimsMod_Init(const SimsLoaderApi* api)
{
    if (!api || api->size<offsetof(SimsLoaderApi,gameBuild)+sizeof(unsigned) || api->version!=SIMSMOD_API_VERSION || !api->Log || !api->SigCheck || !api->Detour || !api->WriteCode) return 1;
    if (SimsMod_GetGame(api)!=SIMSMOD_GAME_COMPLETE || api->exeBase!=0x400000 || api->exeDelta!=0) {
        api->Log("[AgeController] INIT REFUSED - unsupported build or relocated EXE; no patches"); return 2;
    }
    g_api=api;
    api->Log("[AgeController] v1.0 Public Release; Complete Collection; fixed 18:00");
    LoadConfig();
    // Verify all original appearance signatures before any aging detours.
    const int appearancePreflight=AppearancePreflight(api);
    api->Log("[UnifiedCore] appearance preflight=%d",appearancePreflight);
    if(appearancePreflight) {api->Log("[UnifiedCore] INIT REFUSED - appearance signature/API mismatch; no patches");return 3;}
    // Fail closed on all known signature conflicts before installing ANY hook.
    const OrigSig* const allAge[]={
        &kTransition,&kQueue,&kStringSetter,&kAgeWriteSite,&kClock,
        &kCount,&kMember,&kPersonByGuid,&kNeighborByGuid,&kNeighborById,
        &kResidential,&kEnqueue,&kPoll,&kTreeStart,&kGosub,
        &kInWorld,&kInterpreterDispatch,&kPersonPrimitive,&kTryChangeLots,&kTravelTrigger,
        &kAppearanceInit,&kAgeReadSite,&kReadString,&kNeighborCopy,&kInventoryLookup,
        &kInventoryAdd,&kInventoryRemove,&kFamilyLookup,&kInventorySerialize,&kTokenSerialize,
        &kNeighborhoodSerialize,&kLotZoning,&kSelectedPerson,&kNeighborhoodSave,&kBabyCreate,
        &kBabyDispatch,&kBabyReturn,&kBabyRecordGuid,&kMessageDialog,&kSimPump,
        &kSimPumpSite,
    };
    for(auto sig:allAge) {
        char why[160]={};
        if(!api->SigCheck(sig,why,sizeof why)) {
            api->Log("[UnifiedCore] INIT REFUSED - aging signature mismatch VA=%08x (%s); no patches",api->exeBase+sig->rva,why);return 3;
        }
    }
    api->Log("[UnifiedCore] PREFLIGHT OK - 41 aging + 118 appearance signatures; original code verified before patches");
    if (!Check(api,"AgeTransition",&kTransition) || !Check(api,"Request queue (check only)",&kQueue) ||
        !Check(api,"Native string setter",&kStringSetter) || !Check(api,"Age string write site",&kAgeWriteSite)) return 3;
    const char* originalAge=reinterpret_cast<const char*>(api->exeBase+0x2C103C);
    if (originalAge[0]!='2' || originalAge[1]!='7' || originalAge[2]!=0) return 3;
    if (!api->Detour("AgeController.NativeAgeString",&kStringSetter,reinterpret_cast<void*>(&HookStringSetter),&g_stringTrampoline)) {
        api->Log("[AgeController] string setter detour FAILED; no age changes"); return 4;
    }
    if (!api->Detour("AgeController.ChildToAdult",&kTransition,reinterpret_cast<void*>(&HookTransition),&g_trampoline)) {
        api->Log("[AgeController] transition detour FAILED; string hook remains passive"); return 4;
    }
    if (!Check(api,"Simulation step",&kClock) || !Check(api,"Family count",&kCount) || !Check(api,"Family member",&kMember) || !Check(api,"Person by GUID",&kPersonByGuid) || !Check(api,"Neighbor by GUID",&kNeighborByGuid) || !Check(api,"Neighbor by ID",&kNeighborById) || !Check(api,"Residential",&kResidential) || !api->Detour("AgeController.Clock",&kClock,reinterpret_cast<void*>(&HookClock),&g_clockTrampoline)) {
        api->Log("[AgeController] CLOCK unavailable; v0.2c transition fix remains active"); return 0;
    }
    // A failure here leaves v0.3b aging and the manual source fix operational.
    if(Check(api,"Native request enqueue",&kEnqueue) && Check(api,"Native request poll",&kPoll) &&
        api->Detour("AgeController.RequestProcessor",&kQueue,reinterpret_cast<void*>(&HookQueue),&g_queueTrampoline)) {
        g_autoReady=true;
        api->Log("[AgeController] READY - daily aging at 18:00 + automatic native transition at 17; adult target=%d; automatic death requires monitor and gosub signatures",g_config.deathAge);
    } else api->Log("[AgeController] AUTO unavailable; daily aging and manual transition fix remain active");
    if(Check(api,"BHAV tree start",&kTreeStart) && Check(api,"Person primitive dispatch",&kPersonPrimitive) &&
       api->Detour("AgeController.DeathTree",&kTreeStart,reinterpret_cast<void*>(&HookTreeStart),&g_treeTrampoline) &&
       api->Detour("AgeController.DeathPrimitive",&kPersonPrimitive,reinterpret_cast<void*>(&HookPersonPrimitive),&g_primitiveTrampoline)) {
        g_deathReady=true;
        api->Log("[AgeController] DEATH MONITOR READY - global BHAV 393; confirmation only; native deceased age");
    } else api->Log("[AgeController] DEATH MONITOR unavailable; any installed diagnostic hook remains passive");
    if(g_deathReady && Check(api,"GosubObjectTree (call only)",&kGosub) && Check(api,"IsInWorld (call only)",&kInWorld) && Check(api,"Interpreter dispatch (check only)",&kInterpreterDispatch)) {
        g_autoDeathReady=true;
        api->Log("[AgeController] AUTO DEATH READY - threshold=%d; recovery scan=5min after first natural aging edge; retry=60min; last-human hold=%d; serial dispatch; no extra IFF; no forced saves",g_config.deathAge,(int)g_config.protectLastHuman);
    } else api->Log("[AgeController] AUTO DEATH unavailable - hold at age %d",g_config.deathAge-1);
    if(Check(api,"Native TryChangeLots",&kTryChangeLots)&&Check(api,"Travel trigger",&kTravelTrigger)&&Check(api,"Native appearance initialization",&kAppearanceInit)&&
       Check(api,"Native age assignment (check only)",&kAgeReadSite)&&Check(api,"Native string read (call only)",&kReadString)&&
       Check(api,"Neighbor sync (check only)",&kNeighborCopy)&&
       api->Detour("AgeController.TravelTrigger",&kTravelTrigger,reinterpret_cast<void*>(&HookTravelTrigger),&g_travelTrampoline)&&
       api->Detour("AgeController.TravelAgeTrace",&kAppearanceInit,reinterpret_cast<void*>(&HookAppearanceInit),&g_appearanceTrampoline)&&
       api->Detour("AgeController.TryChangeLots",&kTryChangeLots,reinterpret_cast<void*>(&HookTryChangeLots),&g_tryTravelTrampoline)) {
        g_travelReady=true;
        api->Log("[AgeController] TRAVEL AGE READY - explicit round trip; verified resource age; home-only one-shot repair; no external cache");
        g_persistentReady=Check(api,"Inventory lookup (call only)",&kInventoryLookup)&&Check(api,"Inventory add token (call only)",&kInventoryAdd)&&
            Check(api,"Inventory remove token (call only)",&kInventoryRemove)&&Check(api,"Family lookup (call only)",&kFamilyLookup)&&
            Check(api,"Inventory serializer (check only)",&kInventorySerialize)&&Check(api,"Token serializer (check only)",&kTokenSerialize)&&Check(api,"Neighborhood serializer (check only)",&kNeighborhoodSerialize)&&Check(api,"Selected person (call only)",&kSelectedPerson)&&Check(api,"Lot zoning (call only)",&kLotZoning);
        api->Log(g_persistentReady?"[AgeController] TRAVEL PERSIST READY - AGC2 + AGC4; Vacation and zoned Old Town/visits; return-only Downtown/Studio/Magic; no forced saves":"[AgeController] TRAVEL PERSIST unavailable - RAM-only v0.4c1 protection");
        g_saveGuardReady=g_persistentReady&&Check(api,"Neighborhood Save",&kNeighborhoodSave)&&api->Detour("AgeController.TravelSave",&kNeighborhoodSave,reinterpret_cast<void*>(&HookNeighborhoodSave),&g_saveTrampoline);
        api->Log(g_saveGuardReady?"[AgeController] TRAVEL SAVE GUARD READY - pre-return repair + native save trace; Visit Lots host hold":"[AgeController] TRAVEL SAVE GUARD unavailable - pre-return/appearance guard only if persistence ready");
    } else api->Log("[AgeController] TRAVEL AGE unavailable; v0.4c lifecycle retained; any installed travel hook passive");
    if(g_saveGuardReady&&g_deathReady) {
        g_lifecycleReady=true;
        bool copy=api->Detour("AgeController.LifecycleNeighborCopy",&kNeighborCopy,reinterpret_cast<void*>(&HookNeighborCopy),&g_neighborCopyTrampoline);
        api->Log("[AgeController] LIFECYCLE AGE GUARD READY - living household, verified native appearance; neighbor-copy=%d; deceased age native; no forced saves",(int)copy);
    } else api->Log("[AgeController] LIFECYCLE AGE GUARD unavailable; no deceased age writes");
    // Optional UI: a signature or hook failure must not disable aging.
    if(g_autoReady&&g_lifecycleReady&&Check(api,"Native message dialog (call only)",&kMessageDialog)&&Check(api,"Simulator pump caller (check only)",&kSimPumpSite)&&Check(api,"Simulator pump",&kSimPump)&&api->Detour("AgeController.NoticePump",&kSimPump,reinterpret_cast<void*>(&HookSimPump),&g_simPumpTrampoline)) {
        g_noticeReady=true;
        api->Log("[AgeController] NOTICE READY - grouped native dialog; verified age 17/%d increments; 18:00; PL/EN; no forced saves",g_config.deathAge-1);
    } else api->Log("[AgeController] NOTICE unavailable; daily aging at 18:00 remains active");
    // No appearance hooks unless both shared owners and age protections are ready.
    if(!appearancePreflight&&g_saveGuardReady&&g_noticeReady&&g_lifecycleReady&&g_autoReady&&g_autoDeathReady&&g_neighborCopyTrampoline) {
        const int installed=AppearanceInstall();
        api->Log("[UnifiedCore] appearance install=%d sharedSave=1 sharedPump=1 automaticEditor=%d",installed,installed==0);
        if(installed==0&&Check(api,"Baby creation dispatch",&kBabyDispatch)&&Check(api,"Baby creation output",&kBabyReturn)&&Check(api,"Neighbor GUID read",&kBabyRecordGuid)&&Check(api,"Make New Character",&kBabyCreate)&&api->Detour("AgeController.BabyCreate",&kBabyCreate,reinterpret_cast<void*>(&HookBabyCreate),&g_babyTrampoline))g_babyReady=true;
        api->Log("[AgeController] BABY EDIT %s - native Baby.iff BHAV 4112, verified new neighbor, wait for DNA and pupate",g_babyReady?"READY":"unavailable");
        g_cakeReady=installed==0&&g_deathReady&&g_persistentReady&&g_noticeReady&&g_autoReady;
        api->Log("[AgeController] CAKE BRIDGE %s - GUID AC060A01 markers 4220/4221; AGC6 same-day credit; no new detours",g_cakeReady?"READY":"unavailable");
        g_diagReady=g_cakeReady;
        api->Log("[AgeController] DIAGNOSTIC %s - GUID AC070001 markers 4310..4315; read/+1/+10/sync/-1/-10; no new detours",g_diagReady?"READY":"unavailable");
    } else api->Log("[UnifiedCore] appearance inactive; preflight=%d save=%d pump=%d lifecycle=%d auto=%d death=%d neighborCopy=%d",appearancePreflight,(int)g_saveGuardReady,(int)g_noticeReady,(int)g_lifecycleReady,(int)g_autoReady,(int)g_autoDeathReady,(int)(g_neighborCopyTrampoline!=0));
    return 0;
}
