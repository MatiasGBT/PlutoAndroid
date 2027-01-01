// libconvert.so: the converter of textures for io.github.matiasgbt.plutoandroid.Textures.
#include <jni.h>
#include <stdexcept>
#include <vector>
#include <vulkan/vulkan.h>

#include "textures.h"

namespace {
TextureProgress g_progress;  // one package at a time

std::string text(JNIEnv *env, jstring from) {
    const char *chars = env->GetStringUTFChars(from, nullptr);
    std::string out = chars ? chars : "";
    if (chars) env->ReleaseStringUTFChars(from, chars);
    return out;
}
}  // namespace

extern "C" JNIEXPORT jstring JNICALL Java_io_github_matiasgbt_plutoandroid_Textures_convert(JNIEnv *env, jclass, jstring from, jstring to, jint threads) {
    g_progress.bytes = 0;
    g_progress.cancel = false;
    try {
        convert_package(text(env, from), text(env, to), threads, g_progress);
        return nullptr;
    } catch (const std::exception &error) {  // also when there is no memory
        return env->NewStringUTF(error.what());
    }
}

extern "C" JNIEXPORT jlong JNICALL Java_io_github_matiasgbt_plutoandroid_Textures_done(JNIEnv *, jclass) { return g_progress.bytes; }
extern "C" JNIEXPORT void JNICALL Java_io_github_matiasgbt_plutoandroid_Textures_cancel(JNIEnv *, jclass) { g_progress.cancel = true; }

// Whether every GPU of the phone, which is one, reads the original textures.
extern "C" JNIEXPORT jboolean JNICALL Java_io_github_matiasgbt_plutoandroid_Textures_readsOriginal(JNIEnv *, jclass) {
    VkApplicationInfo app = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_1};
    VkInstanceCreateInfo info = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app};
    VkInstance instance;
    if (vkCreateInstance(&info, nullptr, &instance) != VK_SUCCESS) return false;
    uint32_t count = 0;
    vkEnumeratePhysicalDevices(instance, &count, nullptr);
    std::vector<VkPhysicalDevice> devices(count);
    vkEnumeratePhysicalDevices(instance, &count, devices.data());
    bool all = count > 0;
    for (VkPhysicalDevice device : devices) {
        VkPhysicalDeviceFeatures features;
        vkGetPhysicalDeviceFeatures(device, &features);
        all &= features.textureCompressionBC;
    }
    vkDestroyInstance(instance, nullptr);
    return all;
}
