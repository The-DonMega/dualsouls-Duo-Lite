// Retroid Pocket Duo Lite runtime settings, compiled into libhkgpu.so.
// Reads <app files>/duolite.cfg (key=value lines, re-read when it changes):
//   top_height=720       top-screen render height, 16:9 (0 = leave alone)
//   fps=45               frame cap (0 = leave the game's 120). 45 is paced here: Unity rounds it to 30
//   bottom_width=960     bottom HUD texture width, 4:3 like the panel (0 = 2480)
//   bottom_nosync=1      do not wait for the bottom panel's vsync
//   job_threads=2        helper threads the engine may use: 1, 2 or 4
//   detail_test=N        testing only: repeat Inventory descriptions N times (dropped when a setting changes)
// Without the file the defaults below apply. All but bottom_nosync are
// also written by the game's own Video menu (see menuTick).
// The save fix is always on: FUSE storage on some devices returns EINVAL from link(), which breaks
// File.Replace and therefore every save after the first.
#include <android/log.h>
#include <dlfcn.h>
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <jni.h>
#include <link.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "duolite.h"

#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "DUOLITE", __VA_ARGS__)

volatile int duolite_nosync = 0;
int duolite_nobackdrop = 0;
static int c_top, c_fps, c_bw, c_test, c_jobs = 2;

// ---- save fix ------------------------------------------------------------------------------------
static int copyFile(const char* from, const char* to) {
  int in = open(from, O_RDONLY | O_CLOEXEC);
  if (in < 0) return -1;
  int out = open(to, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0660);
  if (out < 0) { int e = errno; close(in); errno = e; return -1; }
  char buf[65536]; ssize_t n; int err = 0;
  while (!err && (n = read(in, buf, sizeof buf)) != 0) {
    if (n < 0) { if (errno != EINTR) err = errno; continue; }
    for (ssize_t o = 0; o < n && !err; ) {
      ssize_t w = write(out, buf + o, n - o);
      if (w >= 0) o += w; else if (errno != EINTR) err = errno;
    }
  }
  if (!err && fsync(out)) err = errno;
  close(in);
  if (close(out) && !err) err = errno;
  if (err) { unlink(to); errno = err; return -1; }
  return 0;
}

static int linkOrCopy(const char* from, const char* to) {
  int r = link(from, to);
  if (r == 0 || errno != EINVAL) return r;
  // The link may exist despite the error. EEXIST would have been returned had `to` existed before the
  // call, so anything there now is our own half-reported link: replace it with a real copy.
  unlink(to);
  r = copyFile(from, to);
  int e = errno;
  LOG("link() EINVAL, copied instead: %s", r ? strerror(e) : "ok");
  errno = e;
  return r;
}

static int patchRelas(uintptr_t base, const Elf64_Rela* r, size_t bytes, const Elf64_Sym* sym, const char* str) {
  int hits = 0;
  for (size_t i = 0; r && i < bytes / sizeof *r; i++) {
    uint32_t s = ELF64_R_SYM(r[i].r_info);
    if (!s || strcmp(str + sym[s].st_name, "link")) continue;
    uintptr_t slot = base + r[i].r_offset, pg = (uintptr_t)sysconf(_SC_PAGESIZE);
    void* page = (void*)(slot & ~(pg - 1));
    if (mprotect(page, pg, PROT_READ | PROT_WRITE)) { LOG("mprotect failed: %s", strerror(errno)); continue; }
    *(void**)slot = (void*)linkOrCopy;
    mprotect(page, pg, PROT_READ);
    hits++;
  }
  return hits;
}

static int onLib(struct dl_phdr_info* in, size_t sz, void* data) {
  (void)sz;
  if (!in->dlpi_name || !strstr(in->dlpi_name, "libil2cpp.so")) return 0;
  uintptr_t base = in->dlpi_addr;
  const Elf64_Dyn* d = 0;
  for (int i = 0; i < in->dlpi_phnum; i++)
    if (in->dlpi_phdr[i].p_type == PT_DYNAMIC) d = (const Elf64_Dyn*)(base + in->dlpi_phdr[i].p_vaddr);
  if (!d) return 1;
  const Elf64_Rela *plt = 0, *rela = 0; size_t pltsz = 0, relasz = 0; const Elf64_Sym* sym = 0; const char* str = 0;
  for (; d->d_tag != DT_NULL; d++) switch (d->d_tag) {
    case DT_JMPREL: plt = (void*)(base + d->d_un.d_ptr); break;
    case DT_PLTRELSZ: pltsz = d->d_un.d_val; break;
    case DT_RELA: rela = (void*)(base + d->d_un.d_ptr); break;
    case DT_RELASZ: relasz = d->d_un.d_val; break;
    case DT_SYMTAB: sym = (void*)(base + d->d_un.d_ptr); break;
    case DT_STRTAB: str = (void*)(base + d->d_un.d_ptr); break;
  }
  if (sym && str) *(int*)data = patchRelas(base, plt, pltsz, sym, str) + patchRelas(base, rela, relasz, sym, str);
  return 1;
}

// First run: bottom-screen layout for this panel, about 10% larger text and icons, black background.
// hkds_layout.json is the port's own override file, so an existing one is left alone.
static void defaultLayout(void) {
  char pkg[128] = {0}, p[256]; int fd = open("/proc/self/cmdline", O_RDONLY);
  if (fd < 0) return;
  ssize_t r = read(fd, pkg, sizeof pkg - 1); close(fd);
  if (r <= 0) return;
  snprintf(p, sizeof p, "/storage/emulated/0/Android/data/%s/files/hkds_layout.json", pkg);
  fd = open(p, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0660);
  if (fd < 0) return;
  static const char j[] = DUOLITE_LAYOUT;
  if (write(fd, j, sizeof j - 1) != (ssize_t)(sizeof j - 1)) LOG("could not write the layout file");
  close(fd);
}

__attribute__((constructor)) static void init(void) {
  int hits = 0;
  dl_iterate_phdr(onLib, &hits);
  defaultLayout();
  LOG("loaded, save fix %s (%d)", hits ? "installed" : "NOT INSTALLED", hits);
}

// ---- engine access (Unity main thread only) ------------------------------------------------------
typedef struct { uint32_t num, den; } RefreshRate;
static void (*SetResolution)(int, int, int, RefreshRate*);
static int (*GetWidth)(void); static int (*GetHeight)(void);
static void (*SetFps)(int); static int (*GetFps)(void); static void (*SetVsync)(int); static int (*GetVsync)(void);
static void* (*FindAll)(void*);
static int (*RtW)(void*); static void (*RtSetW)(void*, int); static void (*RtSetH)(void*, int);
static unsigned char (*RtCreate)(void*); static void (*RtRelease)(void*); static intptr_t (*TexPtr)(void*);
static void* (*il_domain)(void); static const void** (*il_assemblies)(void*, size_t*); static void* (*il_image)(const void*);
static void* (*il_class)(void*, const char*, const char*); static void* (*il_classType)(void*); static void* (*il_typeObj)(void*);
static void* (*il_field)(void*, const char*); static void (*il_getField)(void*, void*, void*); static uint32_t (*il_len)(void*);

static void* (*il_method)(void*, const char*, int); static void* (*il_invoke)(void*, void*, void**, void**);
static void (*il_setField)(void*, void*, void*); static void* (*il_corlib)(void);
static void* (*il_arrayNew)(void*, uintptr_t); static void* (*il_string)(const char*);
static size_t (*il_offset)(void*); static void* (*il_objClass)(void*); static void* (*il_stringN)(const uint16_t*, int); static const void* (*il_methods)(void*, void**); static const char* (*il_methodName)(const void*);
static uint32_t (*il_paramCount)(const void*); static const void* (*il_param)(const void*, uint32_t); static char* (*il_typeName)(const void*);
static void* (*il_gcNew)(void*, int); static void (*il_barrier)(void*, void**, void*);
typedef struct { float x, y, z; } Vec3;
static void (*GetPos)(void*, Vec3*); static void (*SetPos)(void*, const Vec3*); static float (*GetOrtho)(void*);
static unsigned char (*IsActive)(void*); static void (*SetEnabled)(void*, unsigned char);

static int resolve(void) {
  static int state;
  if (state) return state > 0;
  void* h = dlopen("libil2cpp.so", RTLD_NOW | RTLD_NOLOAD);
  if (!h) { LOG("libil2cpp not found"); state = -1; return 0; }
  void* (*ic)(const char*) = (void* (*)(const char*))dlsym(h, "il2cpp_resolve_icall");
  int bad = !ic;
#define SYM(v, n) do { *(void**)&v = dlsym(h, n); if (!v) { LOG("missing %s", n); bad = 1; } } while (0)
#define ICALL(v, n) do { *(void**)&v = ic ? ic("UnityEngine." n) : 0; if (!v) { LOG("missing icall %s", n); bad = 1; } } while (0)
  SYM(il_domain, "il2cpp_domain_get"); SYM(il_assemblies, "il2cpp_domain_get_assemblies"); SYM(il_image, "il2cpp_assembly_get_image");
  SYM(il_class, "il2cpp_class_from_name"); SYM(il_classType, "il2cpp_class_get_type"); SYM(il_typeObj, "il2cpp_type_get_object");
  SYM(il_field, "il2cpp_class_get_field_from_name"); SYM(il_getField, "il2cpp_field_get_value"); SYM(il_len, "il2cpp_array_length");
  SYM(il_method, "il2cpp_class_get_method_from_name"); SYM(il_invoke, "il2cpp_runtime_invoke"); SYM(il_setField, "il2cpp_field_set_value");
  SYM(il_corlib, "il2cpp_get_corlib"); SYM(il_arrayNew, "il2cpp_array_new"); SYM(il_string, "il2cpp_string_new");
  SYM(il_gcNew, "il2cpp_gchandle_new"); SYM(il_barrier, "il2cpp_gc_wbarrier_set_field");
  SYM(il_objClass, "il2cpp_object_get_class"); SYM(il_offset, "il2cpp_field_get_offset"); SYM(il_stringN, "il2cpp_string_new_utf16"); SYM(il_methods, "il2cpp_class_get_methods"); SYM(il_methodName, "il2cpp_method_get_name");
  SYM(il_paramCount, "il2cpp_method_get_param_count"); SYM(il_param, "il2cpp_method_get_param"); SYM(il_typeName, "il2cpp_type_get_name");
  ICALL(SetEnabled, "Behaviour::set_enabled_Injected");
  ICALL(IsActive, "Behaviour::get_isActiveAndEnabled_Injected");
  ICALL(SetResolution, "Screen::SetResolution_Injected"); ICALL(GetWidth, "Screen::get_width"); ICALL(GetHeight, "Screen::get_height");
  ICALL(SetFps, "Application::set_targetFrameRate"); ICALL(GetFps, "Application::get_targetFrameRate");
  ICALL(SetVsync, "QualitySettings::set_vSyncCount"); ICALL(GetVsync, "QualitySettings::get_vSyncCount");
  ICALL(FindAll, "ResourcesAPIInternal::FindObjectsOfTypeAll");
  ICALL(RtW, "RenderTexture::get_width_Injected"); ICALL(RtSetW, "RenderTexture::set_width_Injected"); ICALL(RtSetH, "RenderTexture::set_height_Injected");
  ICALL(RtCreate, "RenderTexture::Create_Injected"); ICALL(RtRelease, "RenderTexture::Release_Injected"); ICALL(TexPtr, "Texture::GetNativeTexturePtr_Injected");
  if (ic) {   // optional: without these only the readout alignment is lost
    *(void**)&GetPos = ic("UnityEngine.Transform::get_localPosition_Injected"); *(void**)&SetPos = ic("UnityEngine.Transform::set_localPosition_Injected");
    *(void**)&GetOrtho = ic("UnityEngine.Camera::get_orthographicSize_Injected");
  }
  state = bad ? -1 : 1;
  LOG("engine access %s", bad ? "FAILED" : "ok");
  return !bad;
}

#define NATIVE(o) (*(void**)((char*)(o) + 16))   // UnityEngine.Object.m_CachedPtr, first field after the object header

static void *hkSelf, *hkRt;   // the HKDualScreen instance and its texture field

static void* findClass(const char* ns, const char* name) {
  size_t n = 0; const void** as = il_assemblies(il_domain(), &n); void* k = 0;
  for (size_t i = 0; i < n && !k; i++) k = il_class(il_image(as[i]), ns, name);
  return k;
}

static int findScreen(void) {
  if (hkSelf) return 1;
  size_t n = 0; const void** as = il_assemblies(il_domain(), &n); void* k = 0;
  for (size_t i = 0; i < n && !k; i++) k = il_class(il_image(as[i]), "", "HKDualScreen");
  if (!k) return 0;
  hkRt = il_field(k, "rt");
  void* arr = hkRt ? FindAll(il_typeObj(il_classType(k))) : 0;
  if (!arr || !il_len(arr)) return 0;
  hkSelf = *(void**)((char*)arr + 32);   // first element, after header + bounds + length; lives for the whole session
  return hkSelf != 0;
}

// Native object behind a UnityEngine.Object field, or 0.
static void* fieldObj(void* field) {
  void* o = 0;
  if (field && findScreen()) il_getField(hkSelf, field, &o);
  return o ? NATIVE(o) : 0;
}

static char path[256];
static int loadCfg(void) {
  static struct timespec last; static int had = -1;
  if (!path[0]) {
    char pkg[128] = {0}; int fd = open("/proc/self/cmdline", O_RDONLY);
    if (fd < 0) return 0;
    ssize_t r = read(fd, pkg, sizeof pkg - 1); close(fd);
    if (r <= 0) return 0;
    snprintf(path, sizeof path, "/storage/emulated/0/Android/data/%s/files/duolite.cfg", pkg);
  }
  struct stat st;
  if (stat(path, &st)) { if (!had) return 0; had = 0; c_top = 720; c_fps = 45; c_bw = 960; c_jobs = 2; duolite_nosync = 1; LOG("no config file, using defaults"); return 1; }
  if (had == 1 && st.st_mtim.tv_sec == last.tv_sec && st.st_mtim.tv_nsec == last.tv_nsec) return 0;
  FILE* f = fopen(path, "re"); if (!f) return 0;
  int top = 0, fps = 0, bw = 0, ns = 0, test = 0, jobs = 2, v; char line[128], key[64];
  while (fgets(line, sizeof line, f)) if (sscanf(line, " %63[a-z_] = %d", key, &v) == 2) {
    if (!strcmp(key, "top_height")) top = v; else if (!strcmp(key, "fps")) fps = v;
    else if (!strcmp(key, "bottom_width")) bw = v; else if (!strcmp(key, "bottom_nosync")) ns = v;
    else if (!strcmp(key, "detail_test")) test = v;
    else if (!strcmp(key, "job_threads")) jobs = v;
  }
  fclose(f);
  had = 1; last = st.st_mtim;
  if (top == 540) top = 480;   // the lowest choice up to 2.0
  c_top = top ? (top < 360 ? 360 : top > 1080 ? 1080 : top) : 0;
  c_fps = fps ? (fps < 20 ? 20 : fps > 120 ? 120 : fps) : 0;
  c_bw = bw ? (bw < 620 ? 620 : bw > 2480 ? 2480 : bw) : 0;
  duolite_nosync = ns != 0; c_test = test < 0 ? 0 : test > 8 ? 8 : test; c_jobs = jobs < 1 ? 1 : jobs > 4 ? 4 : jobs;
  LOG("config top=%d fps=%d bottom=%d nosync=%d jobs=%d", c_top, c_fps, c_bw, duolite_nosync, c_jobs);
  return 1;
}

// Caps that do not divide 60: let Unity run at 60 and hold frames back to the average rate. On a 60 Hz
// panel 45 fps is necessarily uneven (one refresh, then two).
static void pace(int fps) {
  static int64_t next; struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
  int64_t now = t.tv_sec * 1000000000LL + t.tv_nsec, step = 1000000000LL / fps;
  if (next < now - step || next > now + 2 * step) next = now;   // first frame, or fell behind: restart
  if (next > now) {
    struct timespec d = { next / 1000000000LL, next % 1000000000LL };
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &d, 0) == EINTR) {}
  }
  next += step;
}

static void saveCfg(void) {
  char tmp[272]; snprintf(tmp, sizeof tmp, "%s.tmp", path);
  FILE* f = path[0] ? fopen(tmp, "we") : 0;
  if (!f) { LOG("could not save settings: %s", strerror(errno)); return; }
  int bad = fprintf(f, "top_height=%d\nfps=%d\nbottom_width=%d\nbottom_nosync=%d\njob_threads=%d\n", c_top, c_fps, c_bw, duolite_nosync, c_jobs) < 0;
  if (fclose(f) || bad || rename(tmp, path)) LOG("could not save settings: %s", strerror(errno));
}

// ---- the game's own Video menu -------------------------------------------------------------------
// Its Resolution, Frame Rate Cap and Full Screen rows are PC settings that do nothing useful here; Full
// Screen is renamed and becomes the bottom screen's resolution. Helper Threads is an extra row on the Advanced
// screen, made with the port's own code for adding rows (HKGameOptions). While a row is
// on screen we keep our own option list in it and watch which entry is selected. The game refills the
// list whenever the row is enabled, which is how we know to put ours back.
typedef struct {
  const char* cls; int count; const char* text[3]; int val[3]; int* cfg; int isRes;
  const char *caption, *desc;   // set = the Full Screen row, renamed, or an added row
  int added;
  void *k, *list, *index, *localize, *active, *setTo, *updText, *updApply;   // class, fields, methods
  void *obj, *opts; int last, settle, dead, tries, shown;
  void* cap[2]; void* setText;
} MenuRow;
#define ROWS 4
#define FULL_SCREEN 11   // MenuSetting.MenuSettingType.FullScreen
static MenuRow menuRows[ROWS] = {
  { "MenuResolutionSetting", 3, {"854 x 480", "1280 x 720", "1920 x 1080"}, {480, 720, 1080}, &c_top, 1 },
  { "MenuFrameCapSetting", 3, {"30", "45", "60"}, {30, 45, 60}, &c_fps, 0 },
  { "MenuOptionHorizontal", 3, {"800 x 600", "960 x 720", "1280 x 960"}, {800, 960, 1280}, &c_bw, 0,
    "Bottom Screen", "Resolution of the bottom screen. Lower is faster." },
  { "MenuOptionHorizontal", 3, {"1", "2", "4"}, {1, 2, 4}, &c_jobs, 0,
    "Helper Threads", "1 is fastest on the Duo Lite. The original uses 4.", 1 },
};

static void call(MenuRow* r, void* method, void** args) {
  void* ex = 0;
  if (method) il_invoke(method, r->obj, args, &ex);
  if (ex) { LOG("menu row %s: call failed, leaving it alone", r->cls); r->dead = 1; }
}

static int prepRow(MenuRow* r) {
  if (r->k) return 1;
  void* k = findClass("UnityEngine.UI", r->cls), *str = il_class(il_corlib(), "System", "String");
  if (!k || !str) return 0;
  r->list = il_field(k, "optionList"); r->index = il_field(k, "selectedOptionIndex"); r->localize = il_field(k, "localizeText");
  r->setTo = il_method(k, "SetOptionTo", 1); r->updText = il_method(k, "UpdateText", 0);
  if (r->isRes) { r->active = il_field(k, "currentlyActiveResIndex"); r->updApply = il_method(k, "UpdateApplyButton", 0); }
  r->opts = il_arrayNew(str, r->count);
  if (!r->list || !r->index || !r->localize || !r->setTo || !r->updText || !r->opts || (r->isRes && (!r->active || !r->updApply))) return 0;
  il_gcNew(r->opts, 1);   // kept for the whole session
  for (int i = 0; i < r->count; i++) il_barrier(r->opts, (void**)((char*)r->opts + 32) + i, il_string(r->text[i]));
  r->k = k;
  return 1;
}

static int ptrOk(void* o) { return o && NATIVE(o); }
#define ITEM(a, i) (((void**)((char*)(a) + 32))[i])

// Managed getter returning an object. The engine's *_Injected versions return GC handles, not objects.
static void* getObj(void* o, void* method) {
  void *ex = 0, *v = ptrOk(o) ? il_invoke(method, o, 0, &ex) : 0;
  return !ex && ptrOk(v) ? v : 0;
}

// The plain row whose MenuSetting is Full Screen. Cut it off from the game's settings and collect its two
// captions (the larger font is the name, the other the description).
static void* findPlainRow(MenuRow* r, void* arr) {
  void *fSet = il_field(r->k, "menuSetting"), *fApply = il_field(r->k, "applyButton"), *kSet = findClass("", "MenuSetting");
  void *fType = kSet ? il_field(kSet, "settingType") : 0, *row = 0;
  if (!fSet || !fApply || !fType) return 0;
  for (uint32_t i = 0; i < il_len(arr) && !row; i++) {
    void *o = ITEM(arr, i), *ms = 0; int type = 0;
    if (!ptrOk(o)) continue;
    il_getField(o, fSet, &ms);
    if (!ptrOk(ms)) continue;
    il_getField(ms, fType, &type);
    if (type == FULL_SCREEN) row = o;
  }
  void *kLoc = findClass("", "AutoLocalizeTextUI"), *kText = findClass("UnityEngine.UI", "Text");
  void* fText = kLoc ? il_field(kLoc, "textField") : 0;
  if (!row || !fText || !kText) return 0;
  void *kComp = findClass("UnityEngine", "Component"), *kTr = findClass("UnityEngine", "Transform");
  void *mTr = kComp ? il_method(kComp, "get_transform", 0) : 0, *mPar = kTr ? il_method(kTr, "get_parent", 0) : 0;
  if (!mTr || !mPar) return 0;
  void* wrap = getObj(getObj(row, mTr), mPar);
  void *locs = FindAll(il_typeObj(il_classType(kLoc))), *size = il_method(kText, "get_fontSize", 0);
  r->setText = il_method(kText, "set_text", 1);
  if (!wrap || !locs || !size || !r->setText) return 0;
  int best[2] = {0, 0}; r->cap[0] = r->cap[1] = 0;
  for (uint32_t i = 0; i < il_len(locs); i++) {
    void *l = ITEM(locs, i), *t = 0, *ex = 0;
    void* up = getObj(l, mTr);
    for (int d = 0; up && up != wrap && d < 6; d++) up = getObj(up, mPar);
    if (!up || up != wrap) continue;
    il_getField(l, fText, &t);
    if (!ptrOk(t)) continue;
    void* boxed = il_invoke(size, t, 0, &ex);
    if (!boxed || ex) continue;
    int sz = *(int*)((char*)boxed + 16);
    SetEnabled(NATIVE(l), 0);
    if (sz > best[0]) { best[1] = best[0]; r->cap[1] = r->cap[0]; best[0] = sz; r->cap[0] = t; }
    else { best[1] = sz; r->cap[1] = t; }
  }
  if (!r->cap[0]) return 0;
  il_setField(row, fSet, 0); il_setField(row, fApply, 0);
  return row;   // the captions live and die with the row, which the caller keeps a handle on
}

static struct { void *k, *ui, *screen, *build, *captions, *splice, *opt, *rows, *row; int state; } A;   // the added row

static void* nestedClass(void* k, const char* name) {
  void* h = dlopen("libil2cpp.so", RTLD_NOW | RTLD_NOLOAD);
  void* (*next)(void*, void**) = h ? (void* (*)(void*, void**))dlsym(h, "il2cpp_class_get_nested_types") : 0;
  const char* (*nameOf)(void*) = h ? (const char* (*)(void*))dlsym(h, "il2cpp_class_get_name") : 0;
  void *it = 0, *c = 0;
  if (next && nameOf) while ((c = next(k, &it))) if (!strcmp(nameOf(c), name)) return c;
  return 0;
}

static int boxedInt(void* m, void* o) {
  void *ex = 0, *b = ptrOk(o) ? il_invoke(m, o, 0, &ex) : 0;
  return b && !ex ? *(int*)((char*)b + 16) : -1;
}

// The port puts a new row under the one it copied. Move it below the screen's last option and give it that
// option's neighbours for moving up and down. If anything is missing the row stays where it is.
// UIManager's own fields for these options hold their MenuSetting, not the row, so go through the rows themselves.
static void moveToBottom(void* row, void* opt) {
  void* h = dlopen("libil2cpp.so", RTLD_NOW | RTLD_NOLOAD);
  unsigned char (*extends)(void*, void*, unsigned char) = h ? (unsigned char (*)(void*, void*, unsigned char))dlsym(h, "il2cpp_class_is_subclass_of") : 0;
  void *kc = findClass("UnityEngine", "Component"), *kt = findClass("UnityEngine", "Transform"), *ks = findClass("UnityEngine.UI", "Selectable"), *kn = findClass("UnityEngine.UI", "Navigation");
  void *mTr = kc ? il_method(kc, "get_transform", 0) : 0, *mPar = kt ? il_method(kt, "get_parent", 0) : 0, *mIdx = kt ? il_method(kt, "GetSiblingIndex", 0) : 0, *mSet = kt ? il_method(kt, "SetSiblingIndex", 1) : 0;
  void *fNav = ks ? il_field(ks, "m_Navigation") : 0, *fDown = kn ? il_field(kn, "m_SelectOnDown") : 0, *fAbove = il_field(A.k, "above"), *fBelow = il_field(A.k, "below");
  void *kRow = il_objClass(opt), *rows = FindAll(il_typeObj(il_classType(kRow)));
  if (!extends || !rows || !ks || !extends(kRow, ks, 0) || !mTr || !mPar || !mIdx || !mSet || !fNav || !fDown || !fAbove || !fBelow) { LOG("added row: cannot be moved"); return; }
  void *box = getObj(getObj(opt, mTr), mPar), *list = getObj(box, mPar), *last = 0; int at = -1;
  for (uint32_t i = 0; i < il_len(rows); i++) {
    void* o = ITEM(rows, i);
    if (!ptrOk(o) || NATIVE(o) == NATIVE(opt) || !extends(il_objClass(o), kRow, 0) || !IsActive(NATIVE(o))) continue;
    void *b = getObj(getObj(o, mTr), mPar), *l = getObj(b, mPar);
    int n = l && list && NATIVE(l) == NATIVE(list) ? boxedInt(mIdx, b) : -1;
    if (n > at) { at = n; last = o; }
  }
  int mine = boxedInt(mIdx, box);
  if (!last || mine < 0) { LOG("added row: last option not found"); return; }
  if (mine < at) { void *a[1] = { &at }, *ex = 0; il_invoke(mSet, box, a, &ex); if (ex) return; }   // the others close up by one
  void* below = *(void**)((char*)last + il_offset(fNav) + il_offset(fDown) - 16);   // a struct inside the option
  if (!ptrOk(below) || below == opt || !extends(il_objClass(below), ks, 0)) below = 0;
  il_setField(row, fAbove, last); il_setField(row, fBelow, below);
  LOG("added row: now %d, was %d, last option %d, next %s", boxedInt(mIdx, box), mine, at, below ? "ok" : "none");
}

// Once the Advanced screen is open, have the port add a row to it. Its Row object describes the row; the calls that
// read and check its value are borrowed from one of the port's own rows, as menuTick sets the real value.
static void* addRow(MenuRow* r) {
  static void (*getStatic)(void*, void*); static void* (*newObject)(void*);
  if (A.state < 0) return 0;
  if (!A.state) {
    void *h = dlopen("libil2cpp.so", RTLD_NOW | RTLD_NOLOAD), *k = findClass("", "HKGameOptions"), *ku = findClass("", "UIManager");
    *(void**)&getStatic = dlsym(h, "il2cpp_field_static_get_value"); *(void**)&newObject = dlsym(h, "il2cpp_object_new");
    A.k = k ? nestedClass(k, "Row") : 0;
    if (A.k && ku) {
      A.ui = il_field(ku, "_instance"); A.screen = il_field(ku, "advancedVideoMenuScreen"); A.opt = il_field(A.k, "opt"); A.rows = il_field(k, "rows");
      A.build = il_method(k, "Build", 3); A.captions = il_method(k, "ApplyCaptions", 2); A.splice = il_method(k, "Splice", 1);
    }
    A.state = getStatic && newObject && A.ui && A.screen && A.opt && A.rows && A.build && A.captions && A.splice ? 1 : -1;
    LOG("menu row %s: %s", r->caption, A.state > 0 ? "can be added" : "unavailable");
    if (A.state < 0) return 0;
  }
  void *ui = 0, *scr = 0, *list = 0, *items = 0, *model = 0, *v = 0, *opt = 0;
  getStatic(A.ui, &ui); if (!ptrOk(ui)) return 0;
  il_getField(ui, A.screen, &scr); if (!ptrOk(scr) || !IsActive(NATIVE(scr))) return 0;
  getStatic(A.rows, &list);
  void* fItems = list ? il_field(il_objClass(list), "_items") : 0;
  if (fItems) il_getField(list, fItems, &items);
  if (items && il_len(items) > 1) model = ITEM(items, 1);   // Touch Controls: three choices, always available
  void* row = model && il_objClass(model) == A.k ? newObject(A.k) : 0;
  if (!row) { A.state = -1; LOG("menu row %s: no model row", r->caption); return 0; }
  il_gcNew(row, 0);   // never freed: a menu is rebuilt a handful of times at most
  static const char* same[2] = { "Get", "Available" };
  for (int i = 0; i < 2; i++) { void* f = il_field(A.k, same[i]); v = 0; if (f) il_getField(model, f, &v); if (!v) { A.state = -1; return 0; } il_setField(row, f, v); }
  il_setField(row, il_field(A.k, "Label"), il_string(r->caption)); il_setField(row, il_field(A.k, "Desc"), il_string(r->desc));
  il_setField(row, il_field(A.k, "Options"), r->opts);
  unsigned char no = 0; void *a[3] = { scr, row, &no }, *ex = 0;
  il_invoke(A.build, 0, a, &ex);
  il_getField(row, A.opt, &opt);
  if (ex || !ptrOk(opt)) { A.state = -1; LOG("menu row %s: could not be added", r->caption); return 0; }
  A.row = row;
  moveToBottom(row, opt);
  return opt;
}

static void captions(MenuRow* r) {
  if (r->added) {   // the game rebuilds the up/down order whenever the screen opens, so link the row in again too
    unsigned char yes = 1; void *a[2] = { A.row, &yes }, *ex = 0;
    il_invoke(A.captions, 0, a, &ex); ex = 0; il_invoke(A.splice, 0, a, &ex);
    return;
  }
  const char* s[2] = { r->caption, r->desc };
  for (int i = 0; i < 2; i++) if (ptrOk(r->cap[i])) {
    void *a[1] = { il_string(s[i]) }, *ex = 0;
    il_invoke(r->setText, r->cap[i], a, &ex);
  }
}

// Is this row the one the player is on? Asks the EventSystem: the game's rows override OnSelect, so Unity's
// own hasSelection flag stays false on them. Says yes when it cannot tell, so a row can never lock up.
static int isSelected(void* row) {
  static int ready; static void *mCur, *mSel, *mGo;
  if (!ready) {
    void *kEs = findClass("UnityEngine.EventSystems", "EventSystem"), *kComp = findClass("UnityEngine", "Component");
    mCur = kEs ? il_method(kEs, "get_current", 0) : 0; mSel = kEs ? il_method(kEs, "get_currentSelectedGameObject", 0) : 0;
    mGo = kComp ? il_method(kComp, "get_gameObject", 0) : 0;
    ready = 1; LOG("menu selection lookup %s", mCur && mSel && mGo ? "ok" : "unavailable");
  }
  if (!mCur || !mSel || !mGo) return 1;
  void *ex = 0, *es = il_invoke(mCur, 0, 0, &ex);
  if (ex || !ptrOk(es)) return 1;
  void *sel = getObj(es, mSel), *go = getObj(row, mGo);
  return !sel || !go || NATIVE(sel) == NATIVE(go);
}

static void menuTick(unsigned n) {
  for (int i = 0; i < ROWS; i++) {
    MenuRow* r = &menuRows[i];
    if (r->dead) continue;
    if (r->obj && !NATIVE(r->obj)) r->obj = 0;   // destroyed with its scene
    if (!r->obj) {
      if (!r->added && n % 90 != (unsigned)i * 30) continue;
      if (!prepRow(r)) { LOG("menu row %s: not usable", r->cls); r->dead = 1; continue; }
      void* arr = r->added ? 0 : FindAll(il_typeObj(il_classType(r->k)));
      if (!r->added && (!arr || !il_len(arr))) continue;
      r->obj = r->added ? addRow(r) : r->caption ? findPlainRow(r, arr) : ITEM(arr, 0);
      if (!r->obj) { if (r->caption && !r->added && ++r->tries == 5) { LOG("menu row %s: not found", r->caption); r->dead = 1; } continue; }
      il_gcNew(r->obj, 0);   // never freed: a menu is rebuilt a handful of times at most
      LOG("menu row %s: found (%u)", r->caption ? r->caption : r->cls, arr ? il_len(arr) : 1);
    }
    if (r->settle && --r->settle == 0) { *r->cfg = r->val[r->last]; saveCfg(); LOG("menu: %s = %s", r->caption ? r->caption : r->cls, r->text[r->last]); }
    if (!NATIVE(r->obj) || !IsActive(NATIVE(r->obj))) { r->shown = 0; continue; }
    void* list = 0; int idx = 0;
    il_getField(r->obj, r->list, &list); il_getField(r->obj, r->index, &idx);
    // The game moves the entry by itself: whenever the screen opens it looks up the engine's frame rate,
    // which is 60 while we pace 45. Only a move on the row the player has selected is a choice.
    if (list != r->opts || !r->shown || (idx != r->last && !isSelected(r->obj))) {
      r->shown = 1;
      unsigned char no = 0;
      if (!r->settle) for (r->last = 0, idx = 0; idx < r->count; idx++) if (r->val[idx] == *r->cfg) r->last = idx;
      idx = r->last;
      il_setField(r->obj, r->localize, &no); il_setField(r->obj, r->list, r->opts);
      void* a[1] = { &idx }; call(r, r->setTo, a);
    } else if (idx != r->last && idx >= 0 && idx < r->count) { r->last = idx; r->settle = 30; }   // wait until scrolling stops
    else if (n % 4) continue;
    call(r, r->updText, 0);   // the game writes its own wording after a move
    if (r->caption) captions(r);
    if (r->isRes) { il_setField(r->obj, r->active, &r->last); call(r, r->updApply, 0); }   // no Apply button: it is immediate
  }
}

// The port centres the FPS and battery readout on the tab labels' mesh bounds, which reach below the visible
// letters, so it sits low. Lift it onto the letters. The port rewrites these positions every frame it draws the
// row, just before this runs; one still holding our own value was not rewritten and is left alone.
#define ROW_LIFT 0.0354f   // fraction of the half-view, measured on the panel at the default layout
static void alignRow(void) {
  static const char* name[3] = { "statsT", "battLevelT", "battIconT" };
  static void *f[3], *cam, *last[3]; static float y[3]; static int state;
  if (state < 0 || !findScreen()) return;
  if (!state) {
    void* k = findClass("", "HKDualScreen"); int ok = k && GetPos && SetPos && GetOrtho && (cam = il_field(k, "attrCam"));
    for (int i = 0; i < 3 && ok; i++) ok = (f[i] = il_field(k, name[i])) != 0;
    state = ok ? 1 : -1; LOG("readout alignment %s", ok ? "ok" : "unavailable");
    if (!ok) return;
  }
  void* c = fieldObj(cam); if (!c) return;
  float lift = GetOrtho(c) * ROW_LIFT;
  for (int i = 0; i < 3; i++) {
    void* t = fieldObj(f[i]); Vec3 p;
    if (!t) continue;
    GetPos(t, &p);
    if (t == last[i] && p.y == y[i]) continue;
    p.y += lift; SetPos(t, &p); GetPos(t, &p); last[i] = t; y[i] = p.y;
  }
}

// Item descriptions in the Inventory's narrow column: about nine lines fit above the tab row. Shrink only the
// longer ones, just enough. On every tap the port sets the text and its normal size (compDetailFont) again, just
// before this runs; that is the cue to measure.
#define COLUMN 9.5f      // height of the column, in lines at the normal size
#define TIGHTEN -15.0f   // line spacing for shrunk text ...
#define TIGHT 0.87f      // ... and the line height it leaves
static int invoke(void* m, void* o, void* a0, void* a1, void** out) {
  void *a[2] = { a0, a1 }, *ex = 0, *r = il_invoke(m, o, a, &ex);
  if (out) *out = r;
  return !ex;
}

// Component.GetComponent(Type): the string overload has the same name and argument count.
static void* getComponentMethod(void* k) {
  void* it = 0; const void* m;
  while ((m = il_methods(k, &it)))
    if (!strcmp(il_methodName(m), "GetComponent") && il_paramCount(m) == 1 && !strcmp(il_typeName(il_param(m, 0)), "System.Type")) return (void*)m;
  return 0;
}

// The game has two text systems with the same class names: Unity's TMPro, and the older TMProOld that all of the
// game's text and the port's copies of it use. Mixing them up corrupts memory, so check every object.
#define TMP "TMProOld"
static int isA(void* o, void* k) { return ptrOk(o) && il_objClass(o) == k; }

static void fitDetail(void) {
  static int state, wait; static void *fPane, *fCfg, *fFont, *mFind, *mTr, *mGet, *type;
  static void *fText, *fSize, *fSpace, *fInfo, *fLines, *kText, *mSize, *mSpace, *mText, *mMesh;
  static void *pane, *tmp, *seen; static float space0;
  if (state < 0 || !findScreen()) return;
  if (!state) {
    void *k = findClass("", "HKDualScreen"), *kl = findClass("", "HKLayout"), *kg = findClass("UnityEngine", "GameObject");
    void *kc = findClass("UnityEngine", "Component"), *kt = findClass(TMP, "TextMeshPro"), *ki = findClass(TMP, "TMP_TextInfo");
    if (k && kl && kg && kc && kt && ki) {
      fPane = il_field(k, "paneClone"); fCfg = il_field(k, "cfg"); fFont = il_field(kl, "compDetailFont");
      mFind = il_method(k, "FindDeep", 2); mTr = il_method(kg, "get_transform", 0); mGet = getComponentMethod(kc); type = il_typeObj(il_classType(kt)); kText = kt;
      fText = il_field(kt, "m_text"); fSize = il_field(kt, "m_fontSize"); fSpace = il_field(kt, "m_lineSpacing");
      fInfo = il_field(kt, "m_textInfo"); fLines = il_field(ki, "lineCount");
      mSize = il_method(kt, "set_fontSize", 1); mSpace = il_method(kt, "set_lineSpacing", 1); mText = il_method(kt, "set_text", 1); mMesh = il_method(kt, "ForceMeshUpdate", 0);
    }
    state = fPane && fCfg && fFont && mFind && mTr && mGet && type && fText && fSize && fSpace && fInfo && fLines && mSize && mSpace && mText && mMesh ? 1 : -1;
    LOG("description fitting %s", state > 0 ? "ok" : "unavailable");
    if (state < 0) LOG("  classes %d%d%d%d%d%d fields %d%d%d%d%d%d%d%d methods %d%d%d%d%d%d%d", !!k, !!kl, !!kg, !!kc, !!kt, !!ki, !!fPane, !!fCfg, !!fFont,
                       !!fText, !!fSize, !!fSpace, !!fInfo, !!fLines, !!mFind, !!mTr, !!mGet, !!mSize, !!mSpace, !!mText, !!mMesh);
    if (state < 0) return;
    il_gcNew(type, 1);
  }
  void *p = 0, *cfg = 0, *text = 0, *info = 0; float normal = 0, size = 0;
  il_getField(hkSelf, fPane, &p); il_getField(hkSelf, fCfg, &cfg);
  if (!ptrOk(p) || !cfg) { pane = tmp = 0; return; }
  if (p != pane || !ptrOk(tmp)) {
    if (p == pane && wait-- > 0) return;   // it had no description: look again later
    pane = p; tmp = seen = 0; wait = 30;
    void *tr = getObj(p, mTr), *d = 0, *t = 0;
    if (!tr || !invoke(mFind, 0, tr, il_string("Text Desc"), &d) || !ptrOk(d) || !invoke(mGet, d, type, 0, &t) || !isA(t, kText)) return;
    il_getField(t, fSpace, &space0); tmp = t;
  }
  il_getField(cfg, fFont, &normal); il_getField(tmp, fSize, &size); il_getField(tmp, fText, &text);
  if (!text || normal <= 0 || size != normal || text == seen) return;   // the Charms tab uses another size
  if (c_test > 1) {
    int n = *(int*)((char*)text + 16); static uint16_t buf[4096];   // System.String: length, then UTF-16
    if (n > 0 && n * c_test <= 4096) {
      for (int i = 0; i < c_test; i++) memcpy(buf + i * n, (char*)text + 20, n * 2);
      void* rep = il_stringN(buf, n * c_test);
      if (rep && invoke(mText, tmp, rep, 0, 0)) text = rep;
    }
  }
  seen = text;
  float sp = space0; int lines = 0, first = 0;
  if (!invoke(mSpace, tmp, &sp, 0, 0) || !invoke(mMesh, tmp, 0, 0, 0)) return;
  il_getField(tmp, fInfo, &info); if (!info) return;
  il_getField(info, fLines, &lines); first = lines;
  if (lines <= COLUMN) return;
  sp = space0 + TIGHTEN; invoke(mSpace, tmp, &sp, 0, 0);
  for (float f = normal * 0.98f; f >= normal * 0.6f; f -= normal * 0.02f) {
    size = f;
    if (!invoke(mSize, tmp, &size, 0, 0) || !invoke(mMesh, tmp, 0, 0, 0)) return;
    il_getField(info, fLines, &lines);
    if (lines * TIGHT * f / normal <= COLUMN) break;
  }
  seen = 0;   // the same item tapped again comes back at the normal size
  LOG("description: %d lines, shrunk to %d%% (%d lines)", first, (int)(size / normal * 100 + 0.5f), lines);
}

// "PRESS (X)" under an item's name: the port measures the word before its text has settled, so its height is
// hit and miss. Centre the word's first capital on the button instead. The port then holds
// the word at ctrlVerbFinal every frame.
static void alignPrompt(void) {
  static int state; static void *fPlaced, *fFinal, *fVerbT, *fVerb, *fBtn, *fInfo, *fChars, *kText, *mMesh, *mScale, *mBounds; static size_t oLow, oHigh;
  static float last; static int again;
  if (state < 0 || !findScreen()) return;
  if (!state) {
    void *k = findClass("", "HKDualScreen"), *kt = findClass(TMP, "TextMeshPro"), *ki = findClass(TMP, "TMP_TextInfo"), *kc = findClass(TMP, "TMP_CharacterInfo");
    void *kr = findClass("UnityEngine", "Renderer"), *ktr = findClass("UnityEngine", "Transform"), *lo = 0, *hi = 0;
    if (k && kt && ki && kc && kr && ktr) {
      kText = kt; fPlaced = il_field(k, "ctrlPlaced"); fFinal = il_field(k, "ctrlVerbFinal"); fVerbT = il_field(k, "ctrlMyVerbT"); fVerb = il_field(k, "ctrlMyVerbTmp"); fBtn = il_field(k, "ctrlMyGlyph");
      fInfo = il_field(kt, "m_textInfo"); fChars = il_field(ki, "characterInfo"); lo = il_field(kc, "bottomLeft"); hi = il_field(kc, "topRight");
      mMesh = il_method(kt, "ForceMeshUpdate", 0); mScale = il_method(ktr, "get_lossyScale", 0); mBounds = il_method(kr, "get_bounds", 0);
    }
    state = fPlaced && fFinal && fVerbT && fVerb && fBtn && fInfo && fChars && lo && hi && mMesh && mScale && mBounds ? 1 : -1;
    LOG("prompt alignment %s", state > 0 ? "ok" : "unavailable");
    if (state < 0) return;
    oLow = il_offset(lo) - 16; oHigh = il_offset(hi) - 16;   // offsets count an object header that array entries lack
  }
  unsigned char placed = 0; il_getField(hkSelf, fPlaced, &placed);
  if (!placed) { again = 0; return; }
  Vec3 pos; il_getField(hkSelf, fFinal, &pos);
  if (pos.y == last && again <= 0) return;
  again = pos.y == last ? again - 1 : 5;   // newly placed: do it now and check for a few frames
  void *vt = 0, *v = 0, *btn = 0, *info = 0, *chars = 0, *scale = 0, *box = 0;
  il_getField(hkSelf, fVerbT, &vt); il_getField(hkSelf, fVerb, &v); il_getField(hkSelf, fBtn, &btn);
  if (!ptrOk(vt) || !isA(v, kText) || !ptrOk(btn) || !invoke(mMesh, v, 0, 0, 0)) return;
  il_getField(v, fInfo, &info); if (info) il_getField(info, fChars, &chars);
  if (!chars || !il_len(chars) || !invoke(mScale, vt, 0, 0, &scale) || !scale || !invoke(mBounds, btn, 0, 0, &box) || !box) return;
  char* ch = (char*)chars + 32;   // the word's first letter
  float mid = (((Vec3*)(ch + oLow))->y + ((Vec3*)(ch + oHigh))->y) / 2 * ((Vec3*)((char*)scale + 16))->y;
  float y = ((Vec3*)((char*)box + 16))->y - mid;   // Bounds starts with its centre
  if (mid == 0 || y - pos.y > 3 || pos.y - y > 3) { LOG("prompt: ignoring odd offset %.2f", y - pos.y); last = pos.y; again = 0; return; }
  if (y - pos.y > 0.005f || pos.y - y > 0.005f) { LOG("prompt: moved %.2f", y - pos.y); pos.y = y; il_setField(hkSelf, fFinal, &pos); }
  last = pos.y;
}

// ---- bottom-screen icons ---------------------------------------------------------------------------
// The port draws the mod menu's gear over the FPS readout and keeps the save states at the end of that menu.
// Here the gear moves to the gap between the readout and the Inventory tab, and the save states get their own
// icon between the Charms tab and the battery. That icon opens the port's own pane with only the four slots
// listed; the slots are taken out of the mod menu and of Options -> Mods. Both icons show only with the mod menu on.
#define GEAR_X 0.1656f       // icon centres, fraction of the panel width
#define STATES_X 0.8164f
#define ICON_REACH 0.045f    // tap area either side of the centre
#define ICON_TOP 0.82f       // tap area, fraction of the panel height
#define ICON_BOTTOM 0.96f
#define ICON_SCALE 0.208f    // about 48 of 960 lines
#define SLOT1 19             // TW_SLOT1..TW_SLOT4 and the group header in HKDualScreen.Bottom.Tweaks.cs
#define SLOT4 22
#define STATES_HEADER -106
enum { CLOSED, MODS, STATES };

static JavaVM* jvm; static jclass auxClass;
void duolite_java(JNIEnv* env, jclass c) {
  if (auxClass) return;
  (*env)->GetJavaVM(env, &jvm); auxClass = (jclass)(*env)->NewGlobalRef(env, c);
}

static int touchPos(float* x, float* y) {
  static jmethodID mx, my; JNIEnv* e = 0;
  if (!jvm || !auxClass || (*jvm)->GetEnv(jvm, (void**)&e, JNI_VERSION_1_6) != JNI_OK) return 0;
  if (!mx) mx = (*e)->GetStaticMethodID(e, auxClass, "getTouchX", "()F");
  if (mx && !my) my = (*e)->GetStaticMethodID(e, auxClass, "getTouchY", "()F");
  if (!mx || !my) { (*e)->ExceptionClear(e); return 0; }
  *x = (*e)->CallStaticFloatMethod(e, auxClass, mx); *y = (*e)->CallStaticFloatMethod(e, auxClass, my);
  return 1;
}

typedef struct { float r, g, b, a; } Color;
static void (*WorldPos)(void*, Vec3*); static void (*SetWorldPos)(void*, const Vec3*); static void (*SetScale)(void*, const Vec3*);
static void (*SetColor)(void*, const Color*);
static void (*il_classInit)(void*); static void (*il_getStatic)(void*, void*); static void (*il_setStatic)(void*, void*);

static struct {
  void *gearT, *gearSR, *gearTex, *frame, *cam, *battT, *lastTap, *tab, *open, *root, *sel, *arm, *clean;   // HKDualScreen fields
  void *entries, *index, *st, *menuVisible, *slot;                                                 // static and settings fields
  void *ensureGear, *close, *destroy, *getTr, *setPixels, *apply, *color32;
  void *mods, *states;       // the two row lists
  void *icon, *iconSR, *iconFrame;
  int mode, tap, tabTap;
} U;

// Options -> Mods: have the port build its groups now and drop the save states before the screen is made.
static void trimModsMenu(void) {
  void *k = findClass("", "HKModsMenu"), *f = k ? il_field(k, "groups") : 0, *m = k ? il_method(k, "BuildGroups", 0) : 0, *arr = 0;
  if (!f || !m) { LOG("mods menu: groups not found"); return; }
  il_classInit(k);
  if (!invoke(m, 0, 0, 0, 0)) return;
  il_getStatic(f, &arr);
  uint32_t n = arr ? il_len(arr) : 0, drop = n;
  for (uint32_t i = 0; i < n; i++) {
    void *g = ITEM(arr, i), *name = 0, *fn = g ? il_field(il_objClass(g), "Name") : 0;
    if (fn) il_getField(g, fn, &name);
    static const char want[] = "Save states";
    int len = name ? *(int*)((char*)name + 16) : 0, same = len == (int)sizeof want - 1;
    for (int c = 0; c < len && same; c++) same = ((uint16_t*)((char*)name + 20))[c] == want[c];
    if (same) drop = i;
  }
  if (drop == n || n < 2) { LOG("mods menu: save states not found"); return; }
  void* out = il_arrayNew(il_objClass(ITEM(arr, 0)), n - 1);
  if (!out) return;
  for (uint32_t i = 0, o = 0; i < n; i++) if (i != drop) il_barrier(out, (void**)((char*)out + 32) + o++, ITEM(arr, i));
  il_setStatic(f, out);
  LOG("mods menu: save states removed (%u groups left)", n - 1);
}

static int prepIcons(void) {
  void* h = dlopen("libil2cpp.so", RTLD_NOW | RTLD_NOLOAD); if (!h) return 0;
  void* (*ic)(const char*) = (void* (*)(const char*))dlsym(h, "il2cpp_resolve_icall");
  *(void**)&il_classInit = dlsym(h, "il2cpp_runtime_class_init");
  *(void**)&il_getStatic = dlsym(h, "il2cpp_field_static_get_value"); *(void**)&il_setStatic = dlsym(h, "il2cpp_field_static_set_value");
  *(void**)&WorldPos = ic("UnityEngine.Transform::get_position_Injected"); *(void**)&SetWorldPos = ic("UnityEngine.Transform::set_position_Injected");
  *(void**)&SetScale = ic("UnityEngine.Transform::set_localScale_Injected"); *(void**)&SetColor = ic("UnityEngine.SpriteRenderer::set_color_Injected");
  void *k = findClass("", "HKDualScreen"), *kt = findClass("", "HKTweaks"), *ko = findClass("UnityEngine", "Object"), *kc = findClass("UnityEngine", "Component");
  void *kx = findClass("UnityEngine", "Texture2D"), *ki = il_class(il_corlib(), "System", "Int32");
  U.color32 = findClass("UnityEngine", "Color32");
  if (!il_classInit || !il_getStatic || !il_setStatic || !WorldPos || !SetWorldPos || !SetScale || !SetColor || !GetOrtho) { LOG("icons: engine calls missing"); return 0; }
  if (!k || !kt || !ko || !kc || !kx || !ki || !U.color32) { LOG("icons: classes missing"); return 0; }
  struct { void** to; const char* name; } f[] = { {&U.gearT, "gearT"}, {&U.gearSR, "gearSR"}, {&U.gearTex, "gearTex"}, {&U.frame, "frameRoot"}, {&U.cam, "attrCam"},
    {&U.battT, "battIconT"}, {&U.lastTap, "lastTapSeq"}, {&U.tab, "tab"}, {&U.open, "tweaksOpen"}, {&U.root, "tweaksRoot"}, {&U.sel, "twSel"}, {&U.arm, "twArm"},
    {&U.clean, "twCleanInit"}, {&U.entries, "TW_ENTRIES"}, {&U.index, "twIdx"} };
  for (size_t i = 0; i < sizeof f / sizeof *f; i++) if (!(*f[i].to = il_field(k, f[i].name))) { LOG("icons: no field %s", f[i].name); return 0; }
  U.st = il_field(kt, "st"); U.ensureGear = il_method(k, "EnsureGear", 0); U.close = il_method(k, "CloseTweaksPane", 0);
  U.destroy = il_method(ko, "Destroy", 1); U.getTr = il_method(kc, "get_transform", 0); U.setPixels = il_method(kx, "SetPixels32", 1); U.apply = il_method(kx, "Apply", 1);
  if (!U.st || !U.ensureGear || !U.close || !U.destroy || !U.getTr || !U.setPixels || !U.apply) { LOG("icons: methods missing"); return 0; }
  il_classInit(k); il_classInit(kt);
  void* all = 0; il_getStatic(U.entries, &all);
  int n = all ? (int)il_len(all) : 0, *a = all ? (int*)((char*)all + 32) : 0, cut = 0;
  for (int i = 0; i < n; i++) cut += a[i] == STATES_HEADER || (a[i] >= SLOT1 && a[i] <= SLOT4);
  if (cut != 5 || n <= cut) { LOG("icons: unexpected row list"); return 0; }
  U.mods = il_arrayNew(ki, n - cut); U.states = il_arrayNew(ki, cut);
  if (!U.mods || !U.states) return 0;
  il_gcNew(U.mods, 0); il_gcNew(U.states, 0);
  int *m = (int*)((char*)U.mods + 32), *s = (int*)((char*)U.states + 32);
  for (int i = 0; i < n; i++) *(a[i] == STATES_HEADER || (a[i] >= SLOT1 && a[i] <= SLOT4) ? s++ : m++) = a[i];
  il_setStatic(U.entries, U.mods); il_setStatic(U.index, 0);
  il_getField(hkSelf, U.lastTap, &U.tap);
  trimModsMenu();
  return 1;
}

// A floppy disk, 48x48, y up.
static int inDisk(float x, float y) {
  if (x < 6 || x > 42 || y < 6 || y > 42 || x + y > 77) return 0;              // body, one corner cut
  if (y > 29 && y < 39 && x > 14 && x < 32) return x > 25 && x < 29 && y > 31; // shutter and its slot
  if (y > 9 && y < 24 && x > 12 && x < 36) return (y > 13 && y < 15.5f) || (y > 18 && y < 20.5f) ? x > 15 && x < 33 : 0;   // label with two lines
  return 1;
}

// The port makes our icon too: with its gear fields blanked, EnsureGear builds a second one, which gets a new picture.
static int makeIcon(void) {
  void *t = 0, *sr = 0, *tex = 0, *nt = 0, *nsr = 0, *ntex = 0;
  il_getField(hkSelf, U.gearT, &t); il_getField(hkSelf, U.gearSR, &sr); il_getField(hkSelf, U.gearTex, &tex);
  il_setField(hkSelf, U.gearT, 0);
  int ok = invoke(U.ensureGear, hkSelf, 0, 0, 0);
  il_getField(hkSelf, U.gearT, &nt); il_getField(hkSelf, U.gearSR, &nsr); il_getField(hkSelf, U.gearTex, &ntex);
  il_setField(hkSelf, U.gearT, t); il_setField(hkSelf, U.gearSR, sr); il_setField(hkSelf, U.gearTex, tex);
  if (!ok || !ptrOk(nt) || !ptrOk(nsr) || !ptrOk(ntex)) return 0;
  void* px = il_arrayNew(U.color32, 48 * 48); if (!px) return 0;
  uint8_t* c = (uint8_t*)px + 32;
  for (int y = 0; y < 48; y++) for (int x = 0; x < 48; x++, c += 4) {
    int hit = 0;
    for (int i = 0; i < 16; i++) hit += inDisk(x + (i % 4 + 0.5f) / 4, y + (i / 4 + 0.5f) / 4);
    c[0] = c[1] = c[2] = 255; c[3] = (uint8_t)(hit * 235 / 16);
  }
  unsigned char no = 0;
  if (!invoke(U.setPixels, ntex, px, 0, 0) || !invoke(U.apply, ntex, &no, 0, 0)) return 0;
  il_gcNew(nt, 0); il_gcNew(nsr, 0);   // never freed: rebuilt only with the frame
  U.icon = nt; U.iconSR = nsr;
  return 1;
}

static void* tweakState(void) {
  void* st = 0; il_getStatic(U.st, &st);
  if (st && !U.slot) { void* k = il_objClass(st); U.menuVisible = il_field(k, "menuVisible"); U.slot = il_field(k, "stateSlot"); }
  return st && U.menuVisible && U.slot ? st : 0;
}

static void setMode(int want) {
  int was = U.mode; void* st = tweakState();
  unsigned char yes = 1, no = 0; int zero = 0;
  if (!st || (want == was && want == CLOSED)) { U.mode = want; return; }
  if (want == STATES || was == STATES) {   // another set of rows: the port builds the pane again
    void* root = 0;
    invoke(U.close, hkSelf, 0, 0, 0);
    il_getField(hkSelf, U.root, &root);
    if (ptrOk(root)) invoke(U.destroy, 0, root, 0, 0);
    il_setField(hkSelf, U.root, 0);
    il_setStatic(U.entries, want == STATES ? U.states : U.mods); il_setStatic(U.index, 0);
    int sel = 0;
    if (want == STATES) { il_getField(st, U.slot, &sel); sel = SLOT1 + (sel < 1 ? 1 : sel > 4 ? 4 : sel) - 1; }
    il_setField(hkSelf, U.sel, &sel);
  }
  if (want == CLOSED) invoke(U.close, hkSelf, 0, 0, 0);
  else { il_setField(hkSelf, U.arm, &zero); il_setField(hkSelf, U.clean, &no); il_setField(hkSelf, U.open, &yes); }
  U.mode = want;
  LOG("pane: %s", want == STATES ? "save states" : want == MODS ? "mods" : "closed");
}

static void iconTick(void) {
  static int state;
  if (state < 0 || !findScreen()) return;
  if (!state) { state = prepIcons() ? 1 : -1; LOG("bottom icons %s", state > 0 ? "ok" : "unavailable"); if (state < 0) return; }
  void* st = tweakState(); if (!st) return;
  int menuOn = 0; il_getField(st, U.menuVisible, &menuOn);

  // A new number here means the port has just handled a tap on the companion screen. One that hit an icon is
  // ours: work from the state before it, and undo a tab change (the tabs' tap areas are wide).
  unsigned char open = 0; int tap = 0, tab[4] = {0}, want; float x = -1, y = -1;
  il_getField(hkSelf, U.open, &open); il_getField(hkSelf, U.lastTap, &tap); il_getField(hkSelf, U.tab, tab);
  want = !open || !menuOn ? CLOSED : U.mode ? U.mode : MODS;
  if (menuOn && tap != U.tap && touchPos(&x, &y) && ptrOk(U.icon) && y > ICON_TOP && y < ICON_BOTTOM) {
    int hit = x > GEAR_X - ICON_REACH && x < GEAR_X + ICON_REACH ? MODS : x > STATES_X - ICON_REACH && x < STATES_X + ICON_REACH ? STATES : 0;
    if (hit) { want = U.mode == hit ? CLOSED : hit; tab[2] = U.tabTap; il_setField(hkSelf, U.tab, tab); if (open != (want != CLOSED)) open = 2; }
  }
  U.tap = tap; U.tabTap = tab[2];
  if (want != U.mode || open == 2) setMode(want);

  void *frame = 0, *cam = 0, *gear = 0, *gsr = 0, *batt = 0;
  il_getField(hkSelf, U.frame, &frame); il_getField(hkSelf, U.cam, &cam);
  if (!ptrOk(frame) || !ptrOk(cam)) return;
  if (!ptrOk(U.icon) || U.iconFrame != frame) {
    U.iconFrame = frame; U.icon = U.iconSR = 0;
    if (!makeIcon()) { LOG("save-state icon: could not be made"); state = -1; return; }
  }
  void* ct = getObj(cam, U.getTr); if (!ct) return;
  Vec3 c, p; float o = GetOrtho(NATIVE(cam)); WorldPos(NATIVE(ct), &c);
  il_getField(hkSelf, U.battT, &batt);
  static float row = -0.767f;   // the battery sits level with the tab names
  if (ptrOk(batt)) { WorldPos(NATIVE(batt), &p); float v = (p.y - c.y) / o; if (v > -0.95f && v < -0.6f) row = v; }
  float k = ICON_SCALE * o; Vec3 scale = { k, k, 1 };
  p.y = c.y + row * o; p.z = 4; p.x = menuOn ? c.x + (STATES_X * 2 - 1) * o * 4 / 3 : c.x + 10 * o;   // out of view with the mod menu off
  SetWorldPos(NATIVE(U.icon), &p); SetScale(NATIVE(U.icon), &scale);
  Color dim = { 1, 1, 1, 0.6f }, lit = { 1, 1, 1, 1 };
  SetColor(NATIVE(U.iconSR), U.mode == STATES ? &lit : &dim);
  il_getField(hkSelf, U.gearT, &gear); il_getField(hkSelf, U.gearSR, &gsr);
  if (!ptrOk(gear) || !ptrOk(gsr)) return;
  p.x = c.x + (GEAR_X * 2 - 1) * o * 4 / 3;   // the port itself hides the gear with the mod menu off
  SetWorldPos(NATIVE(gear), &p); SetScale(NATIVE(gear), &scale);
  SetColor(NATIVE(gsr), U.mode == MODS ? &lit : &dim);
}

// The save states have the pane to themselves: same arrangement as the port's, with larger text and more space between
// the rows and between SAVE, LOAD and DELETE. The port puts the rows back at its own spacing every frame and then tests taps against
// them, so stretch the pane's root and undo the stretch on each label: drawing and tap areas then agree.
// Pane units: the view is 19.2 x 14.4, centred on the port's anchor.
#define PANE_STRETCH 1.518f    // row step, times the port's 1.12
#define PANE_X -1.2f          // whole pane, left ...
#define PANE_Y -1.354f         // ... and down
#define ROW_TEXT 1.3f
#define BUTTON_TEXT 1.25f
#define TITLE_TEXT 1.25f
#define HEADER_TEXT (TITLE_TEXT * 5.8f / 4.0f)   // the port makes the left heading smaller (4.0) than the right one (5.8)
#define BUTTON_X 3.9f         // from the pane's own origin
// The left heading in the right one's white instead of gold. The port keeps its headings in a list of (label, renderer, id).
static void whiteHeader(void) {
  void *k = findClass("", "HKDualScreen"), *fT = il_field(k, "twDetTitle"), *fL = il_field(k, "twHdrRows"), *title = 0, *list = 0, *items = 0, *f, *m;
  if (fT) il_getField(hkSelf, fT, &title);
  if (fL) il_getField(hkSelf, fL, &list);
  if (list && (f = il_field(il_objClass(list), "_items"))) il_getField(list, f, &items);
  void* head = items && il_len(items) ? *(void**)((char*)items + 32) : 0;
  if (!ptrOk(title) || !isA(head, il_objClass(title)) || !(m = il_method(il_objClass(head), "set_color", 1))) { LOG("save-state pane: heading colour unchanged"); return; }
  Color white = { 1, 1, 1, 0.95f }; invoke(m, head, &white, 0, 0);
}

static void spreadPane(void) {
  static int state; static void *done, *mGo, *mFind, *fRefresh; static void (*GetScale)(void*, Vec3*);
  if (U.mode != STATES) done = 0;   // the pane is built again each time it opens
  if (state < 0 || U.mode != STATES) return;
  if (!state) {
    void *h = dlopen("libil2cpp.so", RTLD_NOW | RTLD_NOLOAD), *kg = findClass("UnityEngine", "GameObject"), *kt = findClass("UnityEngine", "Transform");
    void* (*ic)(const char*) = h ? (void* (*)(const char*))dlsym(h, "il2cpp_resolve_icall") : 0;
    if (ic) *(void**)&GetScale = ic("UnityEngine.Transform::get_localScale_Injected");
    if (kg) mGo = il_method(kg, "get_transform", 0);
    if (kt) mFind = il_method(kt, "Find", 1);
    fRefresh = il_field(findClass("", "HKDualScreen"), "tweaksRefreshAt");
    state = GetScale && mGo && mFind && fRefresh && GetPos && SetPos ? 1 : -1; LOG("save-state pane layout %s", state > 0 ? "ok" : "unavailable");
    if (state < 0) return;
  }
  void *root = 0, *t; il_getField(hkSelf, U.root, &root);
  if (!ptrOk(root) || root == done) return;
  t = getObj(root, mGo); if (!t) return;
  // y: where a label goes in the view; rows keep the port's position
  static const struct { const char* name; float text, y; int place; } L[] = {
    {"TW_-106", HEADER_TEXT, 0, 0}, {"TW_19", ROW_TEXT, 0, 0}, {"TW_20", ROW_TEXT, 0, 0}, {"TW_21", ROW_TEXT, 0, 0}, {"TW_22", ROW_TEXT, 0, 0},
    {"TWV_19", ROW_TEXT, 0, 0}, {"TWV_20", ROW_TEXT, 0, 0}, {"TWV_21", ROW_TEXT, 0, 0}, {"TWV_22", ROW_TEXT, 0, 0},
    {"TW_-99", TITLE_TEXT, 3.2f, 1}, {"TW_-98", 1.2f, 2.1f, 1}, {"TW_-97", BUTTON_TEXT, -1.0f, 1}, {"TW_-96", BUTTON_TEXT, -2.3f, 1}, {"TW_-95", BUTTON_TEXT, -3.6f, 1},
  };
  int found = 0;
  for (size_t i = 0; i < sizeof L / sizeof *L; i++) {
    void *name = il_string(L[i].name), *c = 0; Vec3 v;
    if (!name || !invoke(mFind, t, name, 0, &c) || !ptrOk(c)) { LOG("save-state pane: no %s", L[i].name); continue; }
    GetScale(NATIVE(c), &v); v.x *= L[i].text; v.y *= L[i].text / PANE_STRETCH; SetScale(NATIVE(c), &v);
    if (L[i].place) { GetPos(NATIVE(c), &v); v.x = BUTTON_X; v.y = (L[i].y - PANE_Y) / PANE_STRETCH; SetPos(NATIVE(c), &v); }
    found++;
  }
  Vec3 v; GetPos(NATIVE(t), &v); v.x += PANE_X; v.y += PANE_Y; SetPos(NATIVE(t), &v);
  Vec3 k = { 1, PANE_STRETCH, 1 }; SetScale(NATIVE(t), &k);
  float now = 0; il_setField(hkSelf, fRefresh, &now);   // line the right-hand column up again at once
  whiteHeader();
  done = root; LOG("save-state pane: %d labels placed", found);
}

// The description under the state's name, shortened to make room for the buttons. The port writes its own twice a second;
// keep the first line ("Slot 2 holds a snapshot.") and replace the rest. Done here because changes to the compiled-in
// text only reach new installs.
static void shortDetail(void) {
  static const char tail[] = "LOAD replaces current\nprogress.\n<alpha=#88>Tap twice to confirm.";
  static int state; static void *fBody, *kBody, *mGet, *mSet; enum { TAIL = sizeof tail - 1, MAX = 200 };
  if (state < 0 || U.mode != STATES) return;
  if (!state) { fBody = il_field(findClass("", "HKDualScreen"), "twDetBody"); state = fBody ? 1 : -1; if (state < 0) { LOG("save-state pane: no description field"); return; } }
  void *o = 0, *str = 0; il_getField(hkSelf, fBody, &o);
  if (!ptrOk(o)) return;
  if (il_objClass(o) != kBody) { kBody = il_objClass(o); mGet = il_method(kBody, "get_text", 0); mSet = il_method(kBody, "set_text", 1); }
  if (!mGet || !mSet || !invoke(mGet, o, 0, 0, &str) || !str) return;
  int len = *(int*)((char*)str + 16), line = 0, same; const uint16_t* c = (const uint16_t*)((char*)str + 20);
  while (line < len && c[line] != '\n') line++;
  if (line == len || line + 1 + TAIL > MAX) return;
  line++; same = len == line + TAIL;
  for (int i = 0; i < TAIL && same; i++) same = c[line + i] == (unsigned char)tail[i];
  if (same) return;
  uint16_t out[MAX]; memcpy(out, c, line * 2);
  for (int i = 0; i < TAIL; i++) out[line + i] = (unsigned char)tail[i];
  void* text = il_stringN(out, line + TAIL); if (text) invoke(mSet, o, text, 0, 0);
}

// Two savings of processor time, which is what limits the frame rate on this device:
// - Two job threads instead of four, or one: fastest in tests. Chosen under Options -> Video -> Advanced. The fast cores are busy with the game, the renderer and sound, and waking more
//   helpers for many tiny jobs costs the main thread more than they give back.
// - The backdrop camera stays off while the layout has it draw nothing (bgMask 64). The port enables it again every
//   frame, just before this. Its texture is then never filled, so hkgpu.c must not show it.
#define NO_LAYERS 64
static void saveTime(void) {
  static int ready, all, cur; static void *fCam, *fCfg, *fMask; static void (*SetThreads)(int); static int (*GetThreads)(void);
  if (!findScreen()) return;
  if (!ready) {
    void *k = findClass("", "HKDualScreen"), *kl = findClass("", "HKLayout"), *h = dlopen("libil2cpp.so", RTLD_NOW | RTLD_NOLOAD);
    void* (*ic)(const char*) = h ? (void* (*)(const char*))dlsym(h, "il2cpp_resolve_icall") : 0;
    if (k && kl) { fCam = il_field(k, "bgCaptureCam"); fCfg = il_field(k, "cfg"); fMask = il_field(kl, "bgMask"); }
    if (ic) { *(void**)&SetThreads = ic("Unity.Jobs.LowLevel.Unsafe.JobsUtility::SetJobQueueMaximumActiveThreadCount"); *(void**)&GetThreads = ic("Unity.Jobs.LowLevel.Unsafe.JobsUtility::GetJobQueueWorkerThreadCount"); }
    if (SetThreads && GetThreads) cur = all = GetThreads();
    ready = 1; LOG("time savings: job threads %s, backdrop %s", all ? "ok" : "unavailable", fCam && fCfg && fMask ? "ok" : "unavailable");
  }
  int want = c_jobs < all ? c_jobs : all;
  if (all > 1 && want != cur) { SetThreads(want); cur = want; LOG("job threads: %d of %d", want, all); }
  void* cfg = 0; int mask = 0;
  if (fCam && fCfg && fMask) il_getField(hkSelf, fCfg, &cfg);
  if (cfg) il_getField(cfg, fMask, &mask);
  duolite_nobackdrop = mask == NO_LAYERS;
  void* cam = duolite_nobackdrop ? fieldObj(fCam) : 0;
  if (cam) SetEnabled(cam, 0);
}

// Layout corrections made here because an existing layout file is never rewritten. Only the exact old values are
// replaced, so positions someone chose stay.
// - Popups: the port fits one to the panel with 7% to spare and then lifts it by 10% of the half-view, so a
//   full-height one (the first charm) lost its title. Centre them.
// - 2.0 and 2.1 raised the area name into the row of equipped charms. Give each its own line: charms level with
//   the masks, name level with the geo count.
#define PORT_LIFT 0.10f
#define OLD_NAME_Y 0.55f
#define PORT_CHARMS_Y 0.85f
static void fixLayout(void) {
  static int state; static void *fCfg, *fLift, *fName, *fCharms;
  if (state < 0 || !findScreen()) return;
  if (!state) {
    void *k = findClass("", "HKDualScreen"), *kl = findClass("", "HKLayout");
    if (k && kl) { fCfg = il_field(k, "cfg"); fLift = il_field(kl, "compTutY"); fName = il_field(kl, "compAreaNameY"); fCharms = il_field(kl, "compEquipRowY"); }
    state = fCfg && fLift && fName && fCharms ? 1 : -1; LOG("layout corrections %s", state > 0 ? "ok" : "unavailable");
    if (state < 0) return;
  }
  void* cfg = 0; il_getField(hkSelf, fCfg, &cfg);   // a new object after each reload
  if (!cfg) return;
  float lift = 0, name = 0, charms = 0;
  il_getField(cfg, fLift, &lift); il_getField(cfg, fName, &name); il_getField(cfg, fCharms, &charms);
  if (lift == PORT_LIFT) { lift = 0; il_setField(cfg, fLift, &lift); }
  if (name == OLD_NAME_Y && charms == PORT_CHARMS_Y) {
    name = 0.45f; charms = 0.82f; il_setField(cfg, fName, &name); il_setField(cfg, fCharms, &charms);
  }
}

int duolite_tick(void) {
  static unsigned n; static int ownTex, resWait, setRes, setBw;
  if (!resolve()) return 0;
  if (n++ % 20 == 0) loadCfg();
  menuTick(n);
  alignRow();
  fitDetail();
  alignPrompt();
  iconTick();
  spreadPane();
  shortDetail();
  saveTime();
  fixLayout();
  // resolution: re-assert if the game changes it, but give each request time to take effect
  int wantH = c_top ? c_top : (setRes ? 1080 : 0);
  if (resWait > 0) resWait--;
  else if (wantH && GetHeight() != wantH) {
    RefreshRate rr = {0, 1}; int w = (wantH * 16 / 9 + 1) & ~1;
    LOG("resolution %dx%d -> %dx%d", GetWidth(), GetHeight(), w, wantH);
    SetResolution(w, wantH, 1, &rr); setRes = 1; resWait = 90;
  }
  if (c_fps) { if (GetVsync()) SetVsync(0); int odd = c_fps < 60 && 60 % c_fps, want = odd ? 60 : c_fps; if (GetFps() != want) SetFps(want); if (odd) pace(c_fps); }
  int bw = c_bw ? c_bw : (setBw ? 2480 : 0);
  if (bw && bw != setBw) {
    void* rt = findScreen() ? fieldObj(hkRt) : 0;
    if (rt) {
      int old = RtW(rt), bh = bw * 3 / 4;
      RtRelease(rt); RtSetW(rt, bw); RtSetH(rt, bh);
      int ok = RtCreate(rt); ownTex = (int)TexPtr(rt); setBw = bw;
      LOG("bottom texture %d -> %dx%d ok=%d id=%d", old, bw, bh, ok, ownTex);
    } else if (n % 300 == 1) LOG("bottom texture not found yet");
  }
  return ownTex;   // the C# side caches the old id, so hkgpu.c must use this one when it is non-zero
}
