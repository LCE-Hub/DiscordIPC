#ifndef DISCORD_IPC_CPP_SRC_INCLUDE_ANDROID_RPC_CLIENT_HPP_
#define DISCORD_IPC_CPP_SRC_INCLUDE_ANDROID_RPC_CLIENT_HPP_
#include <string>
namespace discord_ipc_cpp {
namespace android_rpc {
namespace internal_jvm_hooks {
/**
 * \brief stores the JavaVM supplied to JNI_OnLoad.
 *
 * \param vm JavaVM pointer passed as an opaque value so this header stays free
 *           of JNI includes.
 */
void set_vm(void* vm);
}  // namespace internal_jvm_hooks

/**
 * \brief forces the android JNI translation unit into the final shared object.
 */
void touch();

/**
 * \brief starts the java Binder bridge for an application ID.
 *
 * \param client_id Discord app id as a decimal string.
 *
 * \return true when the bridge accepted the connect request.
 */
bool connect(const std::string& client_id);
/**
 * \brief sends one Discord RPC JSON frame through the java Binder bridge.
 *
 * \param frame Serialized RPC frame.
 *
 * \return true when the frame was queued or sent.
 */
bool send_frame(const std::string& frame);
/**
 * \brief disconnects the java Binder bridge.
 *
 * \return success of the request.
 */
bool disconnect();
/**
 * \brief reports whether Discord dispatched a READY event/packet.
 */
bool is_ready();
/**
 * \brief handles an inbound frame forwarded from Java.
 *
 * \param frame serialized RPC frame.
 */
void on_frame(const std::string& frame);
/**
 * \brief handles a Binder close event forwarded from Java.
 *
 * \param code closure code.
 * \param reason closure reason.
 */
void on_close(int code, const std::string& reason);
/**
 * \brief marks the transport ready after the Binder is connected.
 */
void on_ready();
}  // namespace android_rpc

/**
 * \brief stuff.
 */
class AndroidRpcTransport {
 public:
  AndroidRpcTransport() { android_rpc::touch(); }
  bool connect(const std::string& client_id) {
    return android_rpc::connect(client_id);
  }

  bool send_frame(const std::string& frame) {
    return android_rpc::send_frame(frame);
  }

  bool disconnect() { return android_rpc::disconnect(); }
  bool is_ready() const { return android_rpc::is_ready(); }
};
}  // namespace discord_ipc_cpp

#endif  // DISCORD_IPC_CPP_SRC_INCLUDE_ANDROID_RPC_CLIENT_HPP_
