#include "include/android_rpc_client.hpp"
#include <jni.h>
#ifdef __ANDROID__
#include <android/log.h>
#define RPC_LOGI(...) __android_log_print(ANDROID_LOG_INFO, "EmeraldDiscordRpc", __VA_ARGS__)
#define RPC_LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "EmeraldDiscordRpc", __VA_ARGS__)
#else
#define RPC_LOGI(...) ((void)0)
#define RPC_LOGE(...) ((void)0)
#endif
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include "discord_ipc_cpp/json.hpp"
#include "discord_ipc_cpp/parser.hpp"
namespace discord_ipc_cpp::android_rpc {
namespace {
constexpr const char* kBridgeClass = "com/emerald/legacy/DiscordRpcBridge";
JavaVM* g_vm = nullptr;
jclass g_bridge_class = nullptr;
std::atomic_bool g_ready{false};
std::mutex g_class_mutex;
class EnvScope {
 public:
  JNIEnv* env = nullptr;
  bool valid = false;
  EnvScope() {
    if (g_vm == nullptr) {
      return;
    }

    jint status = g_vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
    if (status == JNI_OK) {
      valid = true;
      return;
    }

    if (status != JNI_EDETACHED) {
      return;
    }

#ifdef __ANDROID__
    status = g_vm->AttachCurrentThread(&env, nullptr);
#else
    status = g_vm->AttachCurrentThread(reinterpret_cast<void**>(&env), nullptr);
#endif
    if (status == JNI_OK) {
      attached_ = true;
      valid = true;
    }
  }

  ~EnvScope() {
    if (attached_ && g_vm != nullptr) {
      g_vm->DetachCurrentThread();
    }
  }

  EnvScope(const EnvScope&) = delete;
  EnvScope& operator=(const EnvScope&) = delete;

 private:
  bool attached_ = false;
};

jclass bridge_class(JNIEnv* env) {
  std::lock_guard<std::mutex> lock(g_class_mutex);
  if (g_bridge_class == nullptr) {
    jclass local = env->FindClass(kBridgeClass);
    if (local == nullptr) {
      env->ExceptionClear();
      return nullptr;
    }

    g_bridge_class = static_cast<jclass>(env->NewGlobalRef(local));
    env->DeleteLocalRef(local);
  }

  return g_bridge_class;
}

jmethodID static_method(
  JNIEnv* env, jclass cls, const char* name, const char* signature
) {
  jmethodID method = env->GetStaticMethodID(cls, name, signature);

  if (method == nullptr && env->ExceptionCheck()) {
    env->ExceptionClear();
  }

  return method;
}

bool clear_exception(JNIEnv* env) {
  if (!env->ExceptionCheck()) {
    return true;
  }

  env->ExceptionDescribe();
  env->ExceptionClear();
  return false;
}
}  // namespace

namespace internal_jvm_hooks {
void set_vm(void* vm) { g_vm = static_cast<JavaVM*>(vm); }
}  // namespace internal_jvm_hooks

void cache_bridge_class_from_onload() {
  if (g_vm == nullptr) {
    RPC_LOGE("cache_bridge_class: no JavaVM");
    return;
  }

  JNIEnv* env = nullptr;
  if (g_vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
    RPC_LOGE("cache_bridge_class: GetEnv failed");
    return;
  }

  jclass local = env->FindClass(kBridgeClass);
  if (local == nullptr) {
    env->ExceptionClear();
    RPC_LOGE("cache_bridge_class: FindClass failed for %s", kBridgeClass);
    return;
  }

  std::lock_guard<std::mutex> lock(g_class_mutex);
  g_bridge_class = static_cast<jclass>(env->NewGlobalRef(local));
  env->DeleteLocalRef(local);
  RPC_LOGI("cache_bridge_class: cached global ref");
}

#if defined(__GNUC__)
__attribute__((noinline, used))
#endif
void touch() {
  std::atomic_signal_fence(std::memory_order_seq_cst);
}

bool connect(const std::string& client_id) {
  RPC_LOGI("connect: client_id=%s, vm=%p", client_id.c_str(), (void*)g_vm);
  g_ready.store(false);
  int64_t application_id = 0;
  try {
    application_id = std::stoll(client_id);
  } catch (...) {
    RPC_LOGE("connect: invalid application ID: %s", client_id.c_str());
    return false;
  }

  EnvScope scope;
  if (!scope.valid) {
    RPC_LOGE("connect: failed to get JNIEnv (vm=%p)", (void*)g_vm);
    return false;
  }

  jclass cls = bridge_class(scope.env);
  if (cls == nullptr) {
    RPC_LOGE("connect: FindClass failed for %s", kBridgeClass);
    return false;
  }

  jmethodID method = static_method(scope.env, cls, "connect", "(J)V");
  if (method == nullptr) {
    RPC_LOGE("connect: GetStaticMethodID failed for connect(J)V");
    return false;
  }

  RPC_LOGI("connect: calling Java connect(%lld)", (long long)application_id);
  scope.env->CallStaticVoidMethod(
    cls, method, static_cast<jlong>(application_id)
  );

  bool ok = clear_exception(scope.env);
  RPC_LOGI("connect: Java call returned, ok=%d", ok ? 1 : 0);
  return ok;
}

bool send_frame(const std::string& frame) {
  RPC_LOGI("send_frame: len=%zu, frame=%s", frame.size(), frame.c_str());
  EnvScope scope;
  if (!scope.valid) {
    RPC_LOGE("send_frame: failed to get JNIEnv");
    return false;
  }

  jclass cls = bridge_class(scope.env);
  if (cls == nullptr) {
    RPC_LOGE("send_frame: FindClass failed for %s", kBridgeClass);
    return false;
  }

  jmethodID method = static_method(
    scope.env, cls, "sendFrame", "(Ljava/lang/String;)Z"
  );

  if (method == nullptr) {
    RPC_LOGE("send_frame: GetStaticMethodID failed for sendFrame");
    return false;
  }

  jstring value = scope.env->NewStringUTF(frame.c_str());
  if (value == nullptr) {
    RPC_LOGE("send_frame: NewStringUTF failed");
    clear_exception(scope.env);
    return false;
  }

  jboolean result = scope.env->CallStaticBooleanMethod(cls, method, value);
  scope.env->DeleteLocalRef(value);
  if (!clear_exception(scope.env)) {
    RPC_LOGE("send_frame: Java threw exception");
    return false;
  }

  RPC_LOGI("send_frame: Java returned %d", result == JNI_TRUE ? 1 : 0);
  return result == JNI_TRUE;
}

bool disconnect() {
  g_ready.store(false);
  EnvScope scope;
  if (!scope.valid) {
    return false;
  }

  jclass cls = bridge_class(scope.env);
  if (cls == nullptr) {
    return false;
  }

  jmethodID method = static_method(scope.env, cls, "disconnect", "()V");
  if (method == nullptr) {
    return false;
  }

  scope.env->CallStaticVoidMethod(cls, method);
  return clear_exception(scope.env);
}

bool is_ready() { return g_ready.load(); }
void on_frame(const std::string& frame) {
  RPC_LOGI("on_frame: len=%zu, frame=%s", frame.size(), frame.c_str());
  try {
    json::JSON data = json::Parser::parse(frame);
    auto cmd_value = data.safe_at("cmd");
    if (!cmd_value.has_value() || !cmd_value->is<json::JSONString>()) {
      return;
    }

    auto cmd = cmd_value->as<json::JSONString>();
    if (cmd != "DISPATCH") {
      return;
    }

    auto event_value = data.safe_at("evt");
    if (!event_value.has_value() || !event_value->is<json::JSONString>()) {
      g_ready.store(true);
      return;
    }

    auto event = event_value->as<json::JSONString>();
    if (event == "READY") {
      g_ready.store(true);
    } else if (event == "ERROR") {
      g_ready.store(false);
    }
  } catch (...) {
    //neo: ignore
  }
}

void on_close(int code, const std::string& reason) {
  RPC_LOGI("on_close: code=%d, reason=%s", code, reason.c_str());
  g_ready.store(false);
}

void on_ready() {
  RPC_LOGI("on_ready: Binder connection established");
  g_ready.store(true);
}
}  // namespace discord_ipc_cpp::android_rpc

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void*) {
  RPC_LOGI("JNI_OnLoad: vm=%p", (void*)vm);
  discord_ipc_cpp::android_rpc::internal_jvm_hooks::set_vm(vm);
  discord_ipc_cpp::android_rpc::cache_bridge_class_from_onload();
  return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL
Java_com_emerald_legacy_DiscordRpcBridge_nativeOnFrame(
  JNIEnv* env, jclass, jstring frame
) {
  if (frame == nullptr) {
    return;
  }

  const char* chars = env->GetStringUTFChars(frame, nullptr);
  if (chars == nullptr) {
    return;
  }

  std::string value(chars);
  env->ReleaseStringUTFChars(frame, chars);
  discord_ipc_cpp::android_rpc::on_frame(value);
}

extern "C" JNIEXPORT void JNICALL
Java_com_emerald_legacy_DiscordRpcBridge_nativeOnReady(
  JNIEnv*, jclass
) {
  discord_ipc_cpp::android_rpc::on_ready();
}

extern "C" JNIEXPORT void JNICALL
Java_com_emerald_legacy_DiscordRpcBridge_nativeOnClose(
  JNIEnv* env, jclass, jint code, jstring reason
) {
  std::string value;
  if (reason != nullptr) {
    const char* chars = env->GetStringUTFChars(reason, nullptr);
    if (chars != nullptr) {
      value = chars;
      env->ReleaseStringUTFChars(reason, chars);
    }
  }

  discord_ipc_cpp::android_rpc::on_close(static_cast<int>(code), value);
}
