#include <jni.h>
#include <android/native_window_jni.h>
#include <android/log.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <pthread.h>
#include <unistd.h>
#include <dlfcn.h>
#include <sys/mman.h>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>
#include <sstream>
#include <imgui.h>
#include <imgui_impl_opengl3.h>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "XFIO", __VA_ARGS__)

struct Feat {
    std::string name, type, symbol;
    bool on = false, hasOrig = false;
    uintptr_t addr = 0;
    float fval = 0;
    int32_t ival = 0;
    uint32_t orig = 0;
};

static std::vector<Feat> g_feats;
static std::vector<Feat*> g_freeze;
static std::string g_title = "Game", g_pkg, g_offs;
static pthread_mutex_t g_mx = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_fmx = PTHREAD_MUTEX_INITIALIZER;
static volatile bool g_run = false, g_close = false, g_go = true;
static ANativeWindow* g_win = nullptr;
static pthread_t g_thr, g_fthr;
static EGLDisplay g_dpy = EGL_NO_DISPLAY;
static EGLSurface g_surf = EGL_NO_SURFACE;
static EGLContext g_ctx = EGL_NO_CONTEXT;
static int g_w = 0, g_h = 0;
static bool g_showSettings = false;

static bool mem_w(uintptr_t a, const void* d, size_t n) {
    if (!a || !d || !n) return false;
    long pg = sysconf(_SC_PAGESIZE);
    uintptr_t s = a & ~(uintptr_t)(pg - 1);
    uintptr_t e = (a + n + pg - 1) & ~(uintptr_t)(pg - 1);
    if (mprotect((void*)s, e - s, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) return false;
    memcpy((void*)a, d, n);
    __builtin___clear_cache((char*)a, (char*)(a + n));
    mprotect((void*)s, e - s, PROT_READ | PROT_EXEC);
    return true;
}

static void* il_open() {
    static void* h = dlopen("libil2cpp.so", RTLD_NOW);
    return h;
}

static void patch_ret(uintptr_t p) {
    if (!p) return;
    uint32_t r = 0xD65F03C0;
    mem_w(p, &r, 4);
}

static uintptr_t resolve_il2cpp(const std::string& spec) {
    void* h = il_open();
    if (!h) return 0;
    auto dget = (void*(*)())dlsym(h, "il2cpp_domain_get");
    auto dasm = (void*(*)(void*, const char*))dlsym(h, "il2cpp_domain_assembly_open");
    auto aimg = (void*(*)(void*))dlsym(h, "il2cpp_assembly_get_image");
    auto cfrom = (void*(*)(void*, const char*, const char*))dlsym(h, "il2cpp_class_from_name");
    auto cmeth = (void*(*)(void*, void**))dlsym(h, "il2cpp_class_get_methods");
    auto mname = (const char*(*)(void*))dlsym(h, "il2cpp_method_get_name");
    if (!dget || !dasm || !aimg || !cfrom || !cmeth || !mname) return 0;
    auto pos = spec.find("::");
    if (pos == std::string::npos) return 0;
    std::string cls = spec.substr(0, pos), mth = spec.substr(pos + 2);
    std::string ns, name = cls;
    auto dot = cls.rfind('.');
    if (dot != std::string::npos) {
        ns = cls.substr(0, dot);
        name = cls.substr(dot + 1);
    }
    void* dom = dget();
    void* asm_ = dasm(dom, "Assembly-CSharp.dll");
    if (!asm_) return 0;
    void* img = aimg(asm_);
    if (!img) return 0;
    void* klass = cfrom(img, ns.c_str(), name.c_str());
    if (!klass) return 0;
    void* it = nullptr;
    while (void* m = cmeth(klass, &it)) {
        const char* nm = mname(m);
        if (nm && mth == nm) {
            void* ptr = *(void**)m;
            return (uintptr_t)ptr;
        }
    }
    return 0;
}

static void unlock_all() {
    void* h = il_open();
    if (!h) return;
    auto dget = (void*(*)())dlsym(h, "il2cpp_domain_get");
    auto dasm = (void*(*)(void*, size_t*))dlsym(h, "il2cpp_domain_get_assemblies");
    auto aimg = (void*(*)(void*))dlsym(h, "il2cpp_assembly_get_image");
    auto icnt = (size_t(*)(void*))dlsym(h, "il2cpp_image_get_class_count");
    auto icls = (void*(*)(void*, size_t))dlsym(h, "il2cpp_image_get_class");
    auto cmeth = (void*(*)(void*, void**))dlsym(h, "il2cpp_class_get_methods");
    auto mname = (const char*(*)(void*))dlsym(h, "il2cpp_method_get_name");
    if (!dget || !dasm || !aimg || !icnt || !icls || !cmeth || !mname) return;
    const char* names[] = {
        "isPremium","get_IsPremium","isVip","get_IsVip","isPro","get_IsPro",
        "isActivated","get_IsActivated","hasPurchased","isPurchased",
        "isSubscribed","get_IsSubscribed","checkPremium","checkVip",
        "getMember","isMember"
    };
    void* dom = dget();
    size_t n = 0;
    void** asms = (void**)dasm(dom, &n);
    int patched = 0;
    for (size_t i = 0; i < n; i++) {
        void* img = aimg(asms[i]);
        if (!img) continue;
        size_t cc = icnt(img);
        for (size_t c = 0; c < cc; c++) {
            void* klass = icls(img, c);
            if (!klass) continue;
            void* it = nullptr;
            while (void* m = cmeth(klass, &it)) {
                const char* nm = mname(m);
                if (!nm) continue;
                for (auto t : names) {
                    if (strcmp(nm, t) == 0) {
                        void* ptr = *(void**)m;
                        if (ptr) { patch_ret((uintptr_t)ptr); patched++; }
                    }
                }
            }
        }
    }
    LOGI("unlock_all patched=%d", patched);
}

static void parse_offsets(const std::string& content) {
    std::stringstream ss{content};
    std::string line;
    while (std::getline(ss, line)) {
        if (line.empty() || line[0] == '#') continue;
        char pkg[128], feat[128], type[32], sym[256], val[64];
        int n = sscanf(line.c_str(), "%127[^,],%127[^,],%31[^,],%255[^,],%63s",
                       pkg, feat, type, sym, val);
        if (n < 4) continue;
        if (std::string(pkg) != g_pkg) continue;
        for (auto& f : g_feats) {
            if (f.name != feat) continue;
            f.type = type;
            f.symbol = sym;
            if (strncmp(sym, "0x", 2) == 0) f.addr = (uintptr_t)strtoull(sym, nullptr, 16);
            if (n >= 5) {
                if (f.type == "freeze_f") f.fval = strtof(val, nullptr);
                else if (f.type == "freeze_i") f.ival = (int32_t)strtol(val, nullptr, 10);
            }
            LOGI("offset %s %s type=%s", pkg, feat, type);
        }
    }
}

static void apply_feat(Feat& f, bool on) {
    f.on = on;
    LOGI("toggle %s -> %d (%s)", f.name.c_str(), on, f.type.c_str());
    if (f.name == "Unlock Purchases") { if (on) unlock_all(); return; }
    if (f.type == "ret") {
        if (!f.addr) return;
        if (on) {
            if (!f.hasOrig) { memcpy(&f.orig, (void*)f.addr, 4); f.hasOrig = true; }
            patch_ret(f.addr);
        } else if (f.hasOrig) {
            mem_w(f.addr, &f.orig, 4);
            f.hasOrig = false;
        }
    } else if (f.type == "il2cpp") {
        uintptr_t a = f.addr ? f.addr : resolve_il2cpp(f.symbol);
        if (!a) { LOGI("il2cpp fail: %s", f.symbol.c_str()); return; }
        f.addr = a;
        if (on) patch_ret(a);
    } else if (f.type == "freeze_f" || f.type == "freeze_i") {
        pthread_mutex_lock(&g_fmx);
        if (on) {
            bool there = false;
            for (Feat* p : g_freeze) if (p == &f) there = true;
            if (!there) g_freeze.push_back(&f);
            if (f.type == "freeze_f") mem_w(f.addr, &f.fval, 4);
            else mem_w(f.addr, &f.ival, 4);
        } else {
            for (size_t i = 0; i < g_freeze.size(); i++)
                if (g_freeze[i] == &f) { g_freeze.erase(g_freeze.begin() + i); break; }
        }
        pthread_mutex_unlock(&g_fmx);
    }
}

static void* freeze_thread(void*) {
    while (g_go) {
        pthread_mutex_lock(&g_fmx);
        for (Feat* f : g_freeze) {
            if (!f->addr) continue;
            if (f->type == "freeze_f") mem_w(f->addr, &f->fval, 4);
            else if (f->type == "freeze_i") mem_w(f->addr, &f->ival, 4);
        }
        pthread_mutex_unlock(&g_fmx);
        usleep(80000);
    }
    return nullptr;
}

static bool feat_row(const char* label, bool on) {
    ImGui::PushStyleColor(ImGuiCol_Button,
        on ? ImVec4(0.10f, 0.42f, 0.14f, 1.0f) : ImVec4(0.13f, 0.13f, 0.16f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
        on ? ImVec4(0.13f, 0.50f, 0.17f, 1.0f) : ImVec4(0.20f, 0.20f, 0.24f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.08f, 0.35f, 0.12f, 1.0f));
    char buf[256];
    snprintf(buf, sizeof(buf), "%s: %s", label, on ? "ON" : "OFF");
    bool clicked = ImGui::Button(buf, ImVec2(-1, ImGui::GetFontSize() * 2.1f));
    ImGui::PopStyleColor(3);
    return clicked;
}

static void draw_menu() {
    ImGui::SetNextWindowPos(ImVec2(8, 8), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(620, 0), ImGuiCond_FirstUseEver);
    ImGui::Begin("XFIO MOD", nullptr,
        ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse);

    ImGui::Text("%s", g_title.c_str());
    ImGui::TextColored(ImVec4(0.45f, 0.93f, 0.27f, 1.0f), "XFIO MOD | github.com/Noufale00");
    ImGui::Separator();

    if (!g_showSettings) {
        ImGui::TextColored(ImVec4(1.0f, 0.63f, 0.13f, 1.0f), "Features");
        pthread_mutex_lock(&g_mx);
        if (g_feats.empty()) ImGui::TextDisabled("No features");
        else for (auto& f : g_feats) {
            bool v = f.on;
            if (feat_row(f.name.c_str(), v)) apply_feat(f, !v);
        }
        pthread_mutex_unlock(&g_mx);
        if (ImGui::Button("Settings", ImVec2(-1, 0))) g_showSettings = true;
    } else {
        ImGui::TextColored(ImVec4(1.0f, 0.63f, 0.13f, 1.0f), "Settings");
        static bool s1 = true, s2 = true;
        ImGui::Checkbox("Save feature preferences", &s1);
        ImGui::Checkbox("Auto size vertically", &s2);
        if (ImGui::Button("Close settings", ImVec2(-1, 0))) g_showSettings = false;
    }

    ImGui::Separator();
    float half = (ImGui::GetContentRegionAvail().x - 8.0f) * 0.5f;
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.35f, 0.06f, 0.10f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.55f, 0.10f, 0.15f, 1.0f));
    ImGui::Button("HIDE / KILL (Hold)", ImVec2(half, 0));
    if (ImGui::IsItemActive()) {
        static float hold = 0;
        hold += ImGui::GetIO().DeltaTime;
        if (hold > 1.4f) { g_close = true; hold = 0; }
    }
    ImGui::PopStyleColor(2);
    ImGui::SameLine();
    if (ImGui::Button("MINIMIZE", ImVec2(half, 0))) g_close = true;
    ImGui::End();
}

static void* render_thread(void*) {
    g_dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (g_dpy == EGL_NO_DISPLAY) return nullptr;
    EGLint ma, mi;
    eglInitialize(g_dpy, &ma, &mi);
    const EGLint ca[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
        EGL_ALPHA_SIZE, 8, EGL_DEPTH_SIZE, 16, EGL_NONE };
    EGLConfig cfg; EGLint n = 0;
    eglChooseConfig(g_dpy, ca, &cfg, 1, &n);
    if (!n) return nullptr;
    const EGLint xa[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    g_ctx = eglCreateContext(g_dpy, cfg, EGL_NO_CONTEXT, xa);
    g_surf = eglCreateWindowSurface(g_dpy, cfg, g_win, nullptr);
    if (!eglMakeCurrent(g_dpy, g_surf, g_surf, g_ctx)) return nullptr;
    EGLint w = 0, h = 0;
    eglQuerySurface(g_dpy, g_surf, EGL_WIDTH, &w);
    eglQuerySurface(g_dpy, g_surf, EGL_HEIGHT, &h);
    g_w = w; g_h = h;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2((float)w, (float)h);
    io.IniFilename = nullptr;
    ImGui::StyleColorsDark();
    ImGui::GetStyle().WindowRounding = 10;
    ImGui::GetStyle().FrameRounding = 6;
    ImGui::GetStyle().ScaleAllSizes(1.6f);
    io.FontGlobalScale = 1.6f;
    ImGui_ImplOpenGL3_Init("#version 300 es");

    while (g_run) {
        ImGui_ImplOpenGL3_NewFrame();
        ImGui::NewFrame();
        draw_menu();
        ImGui::Render();
        glViewport(0, 0, g_w, g_h);
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        eglSwapBuffers(g_dpy, g_surf);
        usleep(16000);
    }
    ImGui_ImplOpenGL3_Shutdown();
    ImGui::DestroyContext();
    eglMakeCurrent(g_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroySurface(g_dpy, g_surf);
    eglDestroyContext(g_dpy, g_ctx);
    eglTerminate(g_dpy);
    return nullptr;
}

extern "C" JNIEXPORT void JNICALL
Java_com_xfio_menu_Menu_nativeSetSurface(JNIEnv* e, jclass, jobject s) {
    if (g_run) return;
    g_win = ANativeWindow_fromSurface(e, s);
    if (!g_win) return;
    g_run = true; g_close = false; g_go = true;
    pthread_create(&g_thr, nullptr, render_thread, nullptr);
    pthread_create(&g_fthr, nullptr, freeze_thread, nullptr);
}

extern "C" JNIEXPORT void JNICALL
Java_com_xfio_menu_Menu_nativeOnTouch(JNIEnv*, jclass, jint a, jfloat x, jfloat y) {
    ImGuiIO& io = ImGui::GetIO();
    io.AddMousePosEvent(x, y);
    if (a == 0) io.AddMouseButtonEvent(0, true);
    else if (a == 1) io.AddMouseButtonEvent(0, false);
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_xfio_menu_Menu_nativeShouldClose(JNIEnv*, jclass) {
    if (g_close) { g_close = false; return JNI_TRUE; }
    return JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_com_xfio_menu_Menu_nativeSetFeatures(JNIEnv* e, jclass, jstring csv,
        jstring title, jstring pkg, jstring offsets) {
    const char* cs = csv ? e->GetStringUTFChars(csv, nullptr) : "";
    const char* ts = title ? e->GetStringUTFChars(title, nullptr) : "";
    const char* ps = pkg ? e->GetStringUTFChars(pkg, nullptr) : "";
    const char* os = offsets ? e->GetStringUTFChars(offsets, nullptr) : "";
    pthread_mutex_lock(&g_mx);
    g_title = ts; g_pkg = ps; g_offs = os;
    g_feats.clear();
    std::stringstream ss{std::string(cs)};
    std::string it;
    while (std::getline(ss, it, ','))
        if (!it.empty()) g_feats.push_back({it, "ret", "", false, false, 0, 0, 0, 0});
    pthread_mutex_unlock(&g_mx);
    parse_offsets(g_offs);
    if (cs) e->ReleaseStringUTFChars(csv, cs);
    if (ts) e->ReleaseStringUTFChars(title, ts);
    if (ps) e->ReleaseStringUTFChars(pkg, ps);
    if (os) e->ReleaseStringUTFChars(offsets, os);
    LOGI("features=%zu pkg=%s", g_feats.size(), g_pkg.c_str());
}

extern "C" JNIEXPORT void JNICALL
Java_com_xfio_menu_Menu_nativeDestroy(JNIEnv*, jclass) {
    if (!g_run) return;
    g_run = false; g_go = false;
    pthread_join(g_thr, nullptr);
    if (g_win) { ANativeWindow_release(g_win); g_win = nullptr; }
}
