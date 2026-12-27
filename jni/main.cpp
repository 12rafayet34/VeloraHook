// VeloraHook — native Zygisk module (runs under YukiZygisk), stage 2.
// Hooks the location APIs inside system_server, GMS and Maps with LSPlant (ART hook)
// + ShadowHook (inline hook) + xDL (symbol lookup). No Xposed / Vector involved.

#include <jni.h>
#include <android/log.h>

#include <fcntl.h>
#include <unistd.h>

#include <chrono>
#include <cstring>
#include <functional>
#include <thread>
#include <vector>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>

#include <lsplant.hpp>
#include <shadowhook.h>
#include <xdl.h>

#include "zygisk.hpp"
#include "hook_dex.h"

#define TAG "vhook"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, TAG, __VA_ARGS__)

namespace {

struct Config {
  bool enabled = true;
  std::vector<std::string> targets;
};

Config read_config(int dir_fd) {
  Config c;
  c.targets = {"android", "com.google.android.gms", "com.google.android.apps.maps"};
  if (dir_fd < 0) return c;
  int fd = openat(dir_fd, "config.conf", O_RDONLY | O_CLOEXEC);
  if (fd < 0) return c;
  std::string data;
  char buf[1024];
  ssize_t n;
  while ((n = read(fd, buf, sizeof(buf))) > 0) data.append(buf, (size_t) n);
  close(fd);
  if (data.empty()) return c;

  std::vector<std::string> targets;
  size_t pos = 0;
  while (pos <= data.size()) {
    size_t nl = data.find('\n', pos);
    std::string line = data.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
    pos = (nl == std::string::npos) ? data.size() + 1 : nl + 1;
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    size_t b = line.find_first_not_of(" \t");
    if (b == std::string::npos) continue;
    line = line.substr(b);
    if (line[0] == '#') continue;
    size_t eq = line.find('=');
    if (eq == std::string::npos) continue;
    std::string k = line.substr(0, eq), v = line.substr(eq + 1);
    while (!v.empty() && (v.front() == ' ' || v.front() == '\t')) v.erase(0, 1);
    if (k == "enabled") c.enabled = (v != "0");
    else if (k == "target" && !v.empty()) targets.push_back(v);
  }
  if (!targets.empty()) c.targets = targets;
  return c;
}

JavaVM* g_vm = nullptr;

// Cheap pre-filter: only these processes are worth asking the module dir for.
// Touching getModuleDir() for every app in the system (Duck Detector etc.) has side
// effects in the Zygisk core (daemon round-trip + load-policy restore) and broke some apps.
bool maybe_target(const char* n) {
  if (!n || !*n) return false;
  if (strcmp(n, "android") == 0 || strcmp(n, "system_server") == 0) return true;
  static const char* kPrefix[] = {
      "com.google.android.gms",
      "com.google.android.apps.maps",
      "com.velora.ridekit",
  };
  for (const char* t : kPrefix) {
    const size_t len = strlen(t);
    if (strncmp(n, t, len) == 0 && (n[len] == '\0' || n[len] == ':')) return true;
  }
  return false;
}

bool is_target(const Config& c, const char* name) {
  if (!name) return false;
  for (const std::string& t : c.targets) {
    if (t == "android" || t == "system_server") continue;
    const size_t n = t.size();
    if (strncmp(name, t.c_str(), n) == 0 && (name[n] == '\0' || name[n] == ':')) return true;
  }
  return false;
}

bool server_target(const Config& c) {
  for (const std::string& t : c.targets) {
    if (t == "android" || t == "system_server") return true;
  }
  return false;
}

struct Hs {
  std::mutex mu;
  std::unordered_map<void*, void*> stubs;
};

Hs& hs() {
  static Hs* h = new Hs();
  return *h;
}

bool init_lsplant(JNIEnv* env) {
  static std::mutex mu;
  static bool ok = false;
  std::lock_guard<std::mutex> lock(mu);
  if (ok) return true;
  {
    int sh_rc = shadowhook_init(SHADOWHOOK_MODE_UNIQUE, false);
    LOGI("shadowhook_init=%d errno=%d", sh_rc, shadowhook_get_errno());

    void* art = xdl_open("libart.so", XDL_DEFAULT);
    LOGI("xdl_open libart=%p", art);
    if (!art) {
      LOGE("libart.so not found");
      return false;
    }

    lsplant::InitInfo info{};
    info.inline_hooker = [](void* target, void* hooker) -> void* {
      void* backup = nullptr;
      void* stub = shadowhook_hook_func_addr(target, hooker, &backup);
      if (!stub) {
        LOGE("inline_hooker failed target=%p errno=%d", target, shadowhook_get_errno());
        return nullptr;
      }
      std::lock_guard<std::mutex> g(hs().mu);
      hs().stubs[target] = stub;
      return backup;
    };
    info.inline_unhooker = [](void* func) -> bool {
      Hs& h = hs();
      void* stub = nullptr;
      {
        std::lock_guard<std::mutex> g(h.mu);
        auto it = h.stubs.find(func);
        if (it == h.stubs.end()) return false;
        stub = it->second;
        h.stubs.erase(it);
      }
      return shadowhook_unhook(stub) == 0;
    };
    info.art_symbol_resolver = [art](std::string_view sym) -> void* {
      std::string name(sym);
      void* p = xdl_sym(art, name.c_str(), nullptr);
      return p ? p : xdl_dsym(art, name.c_str(), nullptr);
    };
    info.generated_class_name = "VHooker_";
    info.generated_source_name = "vh";
    info.generated_field_name = "bk";
    info.generated_method_name = "{target}";

    ok = lsplant::Init(env, info);
    LOGI("lsplant init: %s", ok ? "ok" : "FAILED");
  }
  return ok;
}

void vh_resolve_cr(JNIEnv* env, jclass);

jclass g_vhook = nullptr;
jmethodID g_ctor = nullptr;
jmethodID g_cb_mid = nullptr;
jfieldID g_id_fid = nullptr;
jfieldID g_static_fid = nullptr;
jfieldID g_backup_fid = nullptr;

bool load_dex(JNIEnv* env) {
  if (g_vhook) return true;

  jobject buf = env->NewDirectByteBuffer(const_cast<unsigned char*>(kHookDex), kHookDexSize);
  jclass cl = env->FindClass("java/lang/ClassLoader");
  jmethodID get_sys = env->GetStaticMethodID(cl, "getSystemClassLoader", "()Ljava/lang/ClassLoader;");
  jobject parent = env->CallStaticObjectMethod(cl, get_sys);

  jclass imd = env->FindClass("dalvik/system/InMemoryDexClassLoader");
  jmethodID ctor = env->GetMethodID(imd, "<init>", "(Ljava/nio/ByteBuffer;Ljava/lang/ClassLoader;)V");
  jobject loader = env->NewObject(imd, ctor, buf, parent);
  if (!loader) {
    LOGE("dex loader failed");
    env->ExceptionClear();
    return false;
  }

  jmethodID load = env->GetMethodID(cl, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
  jstring name = env->NewStringUTF("com.velora.hook.VHook");
  auto cls = (jclass) env->CallObjectMethod(loader, load, name);
  if (!cls) {
    LOGE("VHook class not found");
    env->ExceptionClear();
    return false;
  }

  g_vhook = (jclass) env->NewGlobalRef(cls);
  g_ctor = env->GetMethodID(g_vhook, "<init>", "()V");
  g_cb_mid = env->GetMethodID(g_vhook, "cb", "([Ljava/lang/Object;)Ljava/lang/Object;");
  g_id_fid = env->GetFieldID(g_vhook, "id", "I");
  g_static_fid = env->GetFieldID(g_vhook, "isStatic", "Z");
  g_backup_fid = env->GetFieldID(g_vhook, "backup", "Ljava/lang/reflect/Method;");
  JNINativeMethod natives[] = {{"resolveCr", "()V", reinterpret_cast<void*>(vh_resolve_cr)}};
  if (env->RegisterNatives(g_vhook, natives, 1) != 0) {
    LOGE("RegisterNatives resolveCr failed");
    env->ExceptionClear();
  }
  if (!g_ctor || !g_cb_mid || !g_id_fid || !g_backup_fid) {
    env->ExceptionClear();
    LOGE("VHook fields missing");
    return false;
  }
  return true;
}

jobject resolve_content_resolver(JNIEnv* env) {
  jobject resolver = nullptr;

  jclass at = env->FindClass("android/app/ActivityThread");
  if (at) {
    jmethodID cur = env->GetStaticMethodID(at, "currentActivityThread", "()Landroid/app/ActivityThread;");
    jobject th = cur ? env->CallStaticObjectMethod(at, cur) : nullptr;
    if (th) {
      jclass ctx_cls = env->FindClass("android/content/Context");
      jmethodID get_cr = env->GetMethodID(ctx_cls, "getContentResolver", "()Landroid/content/ContentResolver;");
      jmethodID get_app = env->GetMethodID(at, "getApplication", "()Landroid/app/Application;");
      jobject app = get_app ? env->CallObjectMethod(th, get_app) : nullptr;
      if (app) resolver = env->CallObjectMethod(app, get_cr);
      if (!resolver) {
        // Only system_server (uid 1000) / root have no Application object. For normal apps
        // (GMS uid 10110 etc.) the system context's resolver reports calling package "android"
        // and every query fails with SecurityException — so keep retrying instead.
        const uid_t uid = getuid();
        if (uid == 1000 || uid == 0) {
          jmethodID get_sys = env->GetMethodID(at, "getSystemContext", "()Landroid/app/ContextImpl;");
          jobject sys_ctx = get_sys ? env->CallObjectMethod(th, get_sys) : nullptr;
          if (sys_ctx) resolver = env->CallObjectMethod(sys_ctx, get_cr);
        }
      }
    }
  }
  if (env->ExceptionCheck()) env->ExceptionClear();
  return resolver;
}

bool set_resolver(JNIEnv* env) {
  if (!g_vhook) return false;
  jobject resolver = resolve_content_resolver(env);
  if (!resolver) {
    LOGE("no ContentResolver yet (will retry in background)");
    return false;
  }
  jfieldID cr_fid = env->GetStaticFieldID(g_vhook, "cr", "Landroid/content/ContentResolver;");
  if (cr_fid) env->SetStaticObjectField(g_vhook, cr_fid, resolver);
  jmethodID mark = env->GetStaticMethodID(g_vhook, "markActive", "()V");
  if (mark) env->CallStaticVoidMethod(g_vhook, mark);
  if (env->ExceptionCheck()) env->ExceptionClear();
  LOGI("resolver set, marked active");
  return true;
}

void vh_resolve_cr(JNIEnv* env, jclass) { set_resolver(env); }

void start_lazy_resolver(JavaVM* vm) {
  if (!vm) return;
  LOGI("lazy resolver thread starting");
  std::thread([vm]() {
    for (int i = 0; i < 200; ++i) {
      std::this_thread::sleep_for(std::chrono::milliseconds(300));
      JNIEnv* env = nullptr;
      bool attached = false;
      if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
        if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK) continue;
        attached = true;
      }
      if (env && g_vhook && set_resolver(env)) {
        LOGI("lazy resolver done");
        break;
      }
      if (attached) vm->DetachCurrentThread();
    }
  }).detach();
}

void hook_one(JNIEnv* env, jclass cls, const char* name, const char* sig, int id, bool is_static) {
  if (!cls) return;
  jmethodID mid = is_static ? env->GetStaticMethodID(cls, name, sig) : env->GetMethodID(cls, name, sig);
  if (!mid) {
    env->ExceptionClear();
    LOGI("skip %s (not found)", name);
    return;
  }
  jobject target = env->ToReflectedMethod(cls, mid, is_static ? JNI_TRUE : JNI_FALSE);
  if (!target) {
    env->ExceptionClear();
    return;
  }
  jobject hooker = env->NewObject(g_vhook, g_ctor);
  if (!hooker) {
    env->ExceptionClear();
    return;
  }
  env->SetIntField(hooker, g_id_fid, id);
  if (g_static_fid) env->SetBooleanField(hooker, g_static_fid, is_static ? JNI_TRUE : JNI_FALSE);
  jobject cb = env->ToReflectedMethod(g_vhook, g_cb_mid, JNI_FALSE);
  jobject backup = lsplant::Hook(env, target, hooker, cb);
  if (backup) {
    env->SetObjectField(hooker, g_backup_fid, backup);
    env->NewGlobalRef(hooker);
    LOGI("hooked %s", name);
  } else {
    env->ExceptionClear();
    LOGE("hook failed %s", name);
  }
}

bool g_installed = false;

void install_hooks(JNIEnv* env);

void start_retry_install(JavaVM* vm) {
  if (!vm) return;
  LOGI("install retry thread starting");
  std::thread([vm]() {
    for (int i = 0; i < 60 && !g_installed; ++i) {
      std::this_thread::sleep_for(std::chrono::milliseconds(500));
      JNIEnv* env = nullptr;
      bool attached = false;
      if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
        if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK) continue;
        attached = true;
      }
      if (env && !g_installed) {
        LOGI("install retry %d", i);
        install_hooks(env);
      }
      if (g_installed) { LOGI("install retry succeeded"); break; }
      if (attached) vm->DetachCurrentThread();
    }
  }).detach();
}

void install_hooks(JNIEnv* env) {
  if (g_installed) return;
  if (!init_lsplant(env)) {
    LOGE("install: lsplant init failed (will retry)");
    start_retry_install(g_vm);
    return;
  }
  g_installed = true;
  if (!load_dex(env)) { LOGE("install: dex load failed"); return; }
  if (!set_resolver(env)) start_lazy_resolver(g_vm);

  jclass loc = env->FindClass("android/location/Location");
  hook_one(env, loc, "getLatitude", "()D", 1, false);
  hook_one(env, loc, "getLongitude", "()D", 2, false);
  hook_one(env, loc, "isMock", "()Z", 3, false);
  hook_one(env, loc, "isFromMockProvider", "()Z", 4, false);
  hook_one(env, loc, "setMock", "(Z)V", 5, false);
  env->ExceptionClear();

  jclass lm = env->FindClass("android/location/LocationManager");
  hook_one(env, lm, "getLastKnownLocation",
           "(Ljava/lang/String;)Landroid/location/Location;", 6, false);
  hook_one(env, lm, "requestLocationUpdates",
           "(Ljava/lang/String;JFLandroid/location/LocationListener;)V", 12, false);
  hook_one(env, lm, "requestLocationUpdates",
           "(Ljava/lang/String;JFLandroid/location/LocationListener;Landroid/os/Looper;)V", 13, false);
  hook_one(env, lm, "getCurrentLocation",
           "(Ljava/lang/String;Landroid/os/CancellationSignal;Ljava/util/concurrent/Executor;Ljava/util/function/Consumer;)V",
           14, false);
  hook_one(env, lm, "getBestProvider",
           "(Landroid/location/Criteria;Z)Ljava/lang/String;", 15, false);
  env->ExceptionClear();

  jclass fused = env->FindClass("com/google/android/gms/location/FusedLocationProviderClient");
  if (fused) {
    hook_one(env, fused, "getLastLocation", "()Lcom/google/android/gms/tasks/Task;", 16, false);
    hook_one(env, fused, "getCurrentLocation",
             "(ILcom/google/android/gms/tasks/CancellationToken;)Lcom/google/android/gms/tasks/Task;",
             17, false);
    hook_one(env, fused, "requestLocationUpdates",
             "(Lcom/google/android/gms/location/LocationRequest;"
             "Lcom/google/android/gms/location/LocationCallback;Landroid/os/Looper;)V",
             18, false);
  }
  env->ExceptionClear();

  jclass appops = env->FindClass("android/app/AppOpsManager");
  hook_one(env, appops, "checkOp", "(Ljava/lang/String;ILjava/lang/String;)I", 7, false);
  hook_one(env, appops, "checkOpNoThrow", "(Ljava/lang/String;ILjava/lang/String;)I", 8, false);
  hook_one(env, appops, "checkOp", "(Ljava/lang/String;I)I", 9, false);
  hook_one(env, appops, "checkOpNoThrow", "(Ljava/lang/String;I)I", 10, false);
  env->ExceptionClear();

  jclass secure = env->FindClass("android/provider/Settings$Secure");
  hook_one(env, secure, "getString",
           "(Landroid/content/ContentResolver;Ljava/lang/String;)Ljava/lang/String;", 11, true);
  env->ExceptionClear();
}

class VeloraHook : public zygisk::ModuleBase {
 public:
  void onLoad(zygisk::Api* api, JNIEnv* env) override {
    api_ = api;
    env_ = env;
    if (env) { env->GetJavaVM(&vm_); g_vm = vm_; }
    LOGI("loaded env=%d vm=%d api=%d", env != nullptr, vm_ != nullptr, api != nullptr);
  }

  void preAppSpecialize(zygisk::AppSpecializeArgs* args) override {
    target_ = false;
    name_.clear();
    LOGI("preApp env=%d args=%d", env_ != nullptr, args != nullptr);
    if (!env_ || !args || !args->nice_name) return;
    const char* n = env_->GetStringUTFChars(args->nice_name, nullptr);
    if (n) {
      name_ = n;
      env_->ReleaseStringUTFChars(args->nice_name, n);
    }
    if (name_.empty()) return;
    if (!maybe_target(name_.c_str())) {
      // Not one of our targets: get our .so unmapped right after specialize so other apps
      // (detectors like Duck Detector read /proc/self/maps) never see it.
      if (api_) api_->setOption(zygisk::DLCLOSE_MODULE_LIBRARY);
      return;
    }
    LOGI("preApp name='%s'", name_.c_str());
    int dir_fd = api_ ? api_->getModuleDir() : -1;
    LOGI("module dir fd=%d", dir_fd);
    Config cfg = read_config(dir_fd);
    if (dir_fd >= 0) close(dir_fd);
    target_ = cfg.enabled && is_target(cfg, name_.c_str());
    if (target_) {
      LOGI("target %s (cfg enabled=%d, %zu entries)", name_.c_str(),
           cfg.enabled ? 1 : 0, cfg.targets.size());
    } else {
      if (api_) api_->setOption(zygisk::DLCLOSE_MODULE_LIBRARY);
    }
  }

  void postAppSpecialize(const zygisk::AppSpecializeArgs*) override {
    if (!target_) return;
    JNIEnv* env = get_env();
    if (!env) return;
    LOGI("inject %s", name_.c_str());
    install_hooks(env);
  }

  void preServerSpecialize(zygisk::ServerSpecializeArgs*) override {
    int dir_fd = api_ ? api_->getModuleDir() : -1;
    Config cfg = read_config(dir_fd);
    if (dir_fd >= 0) close(dir_fd);
    target_ = cfg.enabled && server_target(cfg);
    name_ = "system_server";
    LOGI("server target=%d (cfg enabled=%d, %zu entries)", target_ ? 1 : 0,
         cfg.enabled ? 1 : 0, cfg.targets.size());
  }

  void postServerSpecialize(const zygisk::ServerSpecializeArgs*) override {
    JNIEnv* env = get_env();
    if (!env) return;
    LOGI("inject system_server");
    install_hooks(env);
  }

 private:
  JNIEnv* get_env() {
    if (!vm_) return nullptr;
    JNIEnv* env = nullptr;
    if (vm_->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
      if (vm_->AttachCurrentThread(&env, nullptr) != JNI_OK) return nullptr;
    }
    return env;
  }

  zygisk::Api* api_ = nullptr;
  JNIEnv* env_ = nullptr;
  JavaVM* vm_ = nullptr;
  bool target_ = false;
  std::string name_;
};

}  // namespace

REGISTER_ZYGISK_MODULE(VeloraHook)
