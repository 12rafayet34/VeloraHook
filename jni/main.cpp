// VeloraHook — native Zygisk module (runs under YukiZygisk).
// Stage 1: prove injection works for the three targets YukiZygisk / system_server / GMS / Maps.
// Stage 2 will add the ART hooks (Location, LocationManager, FusedLocation, AppOps, Settings).

#include <jni.h>
#include <android/log.h>

#include <cstring>
#include <string>

#include "zygisk.hpp"

#define TAG "vhook"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)

namespace {

const char* kTargets[] = {
    "com.google.android.gms",
    "com.google.android.apps.maps",
};

bool is_target(const char* name) {
  if (!name) return false;
  for (const char* t : kTargets) {
    const size_t n = strlen(t);
    if (strncmp(name, t, n) == 0 && (name[n] == '\0' || name[n] == ':')) return true;
  }
  return false;
}

class VeloraHook : public zygisk::ModuleBase {
 public:
  void onLoad(zygisk::Api* api, JNIEnv* env) override {
    api_ = api;
    env_ = env;
    if (env) env->GetJavaVM(&vm_);
    LOGI("loaded");
  }

  void preAppSpecialize(zygisk::AppSpecializeArgs* args) override {
    target_ = false;
    name_.clear();
    if (!env_ || !args || !args->nice_name) return;
    const char* n = env_->GetStringUTFChars(args->nice_name, nullptr);
    if (n) {
      name_ = n;
      target_ = is_target(n);
      env_->ReleaseStringUTFChars(args->nice_name, n);
    }
    if (target_) LOGI("pre-app %s", name_.c_str());
  }

  void postAppSpecialize(const zygisk::AppSpecializeArgs*) override {
    if (!target_) return;
    LOGI("injected %s", name_.c_str());
    // stage 2: install hooks here
  }

  void preServerSpecialize(zygisk::ServerSpecializeArgs*) override {
    target_ = true;
    name_ = "system_server";
    LOGI("pre-server");
  }

  void postServerSpecialize(const zygisk::ServerSpecializeArgs*) override {
    LOGI("injected system_server");
    // stage 2: install hooks here
  }

 private:
  zygisk::Api* api_ = nullptr;
  JNIEnv* env_ = nullptr;
  JavaVM* vm_ = nullptr;
  bool target_ = false;
  std::string name_;
};

}  // namespace

REGISTER_ZYGISK_MODULE(VeloraHook)
