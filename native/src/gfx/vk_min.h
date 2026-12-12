// vk_min.h — v5.0 VulkanBackend'in kullandığı Vulkan C ABI alt kümesi (Khronos vulkan_core.h ile aynı yerleşim).
// Vulkan SDK ya da başlık bağımlılığı olmasın diye yalnızca yoklamanın ihtiyacı olan türler burada. Hiçbir sembol
// bağlanmaz: tüm fonksiyonlar vk_loader ile çalışma anında vkGetInstanceProcAddr üzerinden alınır.
#pragma once
#include <cstddef>
#include <cstdint>

#if defined(_WIN32) && !defined(_WIN64)
#define HVK_CALL __stdcall
#else
#define HVK_CALL
#endif

namespace hybrid::vk {

using Result = std::int32_t;
constexpr Result kSuccess = 0, kIncomplete = 5;

using Instance = struct InstanceT*;              // dispatchable tutamaçlar: işaretçi
using PhysicalDevice = struct PhysicalDeviceT*;
using VoidFn = void(HVK_CALL*)();

constexpr std::uint32_t make_version(std::uint32_t major, std::uint32_t minor, std::uint32_t patch) {
    return (major << 22U) | (minor << 12U) | patch;
}
constexpr std::uint32_t version_major(std::uint32_t v) { return (v >> 22U) & 0x7FU; }
constexpr std::uint32_t version_minor(std::uint32_t v) { return (v >> 12U) & 0x3FFU; }
constexpr std::uint32_t version_patch(std::uint32_t v) { return v & 0xFFFU; }

constexpr std::int32_t kStypeApplicationInfo = 0;
constexpr std::int32_t kStypeInstanceCreateInfo = 1;
constexpr std::int32_t kStypePhysicalDeviceProperties2 = 1000059001;
constexpr std::int32_t kStypePhysicalDeviceDriverProperties = 1000196000;

struct ApplicationInfo {
    std::int32_t sType;
    const void* pNext;
    const char* pApplicationName;
    std::uint32_t applicationVersion;
    const char* pEngineName;
    std::uint32_t engineVersion;
    std::uint32_t apiVersion;
};

struct InstanceCreateInfo {
    std::int32_t sType;
    const void* pNext;
    std::uint32_t flags;
    const ApplicationInfo* pApplicationInfo;
    std::uint32_t enabledLayerCount;
    const char* const* ppEnabledLayerNames;
    std::uint32_t enabledExtensionCount;
    const char* const* ppEnabledExtensionNames;
};

// VkPhysicalDeviceProperties'in baş kısmı. Tam yapı 824 bayt (limits + sparseProperties); sürücü tamamını yazar,
// bu yüzden her zaman PropsBuf içinde kullanılır.
struct PropsHead {
    std::uint32_t apiVersion;
    std::uint32_t driverVersion;
    std::uint32_t vendorID;
    std::uint32_t deviceID;
    std::uint32_t deviceType;  // 0 diğer, 1 tümleşik, 2 harici, 3 sanal, 4 CPU
    char deviceName[256];
};
constexpr std::size_t kPropsFullSize = 824;
struct alignas(8) PropsBuf {
    PropsHead head;
    unsigned char rest[1024 - sizeof(PropsHead)];  // 824 bayttan büyük: sürücü taşamaz
};
static_assert(sizeof(PropsBuf) >= kPropsFullSize, "PropsBuf");

struct DriverProperties {  // VkPhysicalDeviceDriverProperties (Vulkan 1.2 / VK_KHR_driver_properties)
    std::int32_t sType;
    void* pNext;
    std::uint32_t driverID;
    char driverName[256];
    char driverInfo[256];
    std::uint8_t conformance[4];
};

struct Properties2 {  // VkPhysicalDeviceProperties2: properties 16. bayttan başlar
    std::int32_t sType;
    void* pNext;
    PropsBuf properties;
};
static_assert(offsetof(Properties2, properties) == 16, "Properties2 yerlesimi");

struct ExtensionProperties {
    char extensionName[256];
    std::uint32_t specVersion;
};

struct QueueFamilyProperties {
    std::uint32_t queueFlags;  // 1 grafik, 2 compute, 4 transfer
    std::uint32_t queueCount;
    std::uint32_t timestampValidBits;
    std::uint32_t granularity[3];
};
static_assert(sizeof(QueueFamilyProperties) == 24, "QueueFamilyProperties");

using PFN_GetInstanceProcAddr = VoidFn(HVK_CALL*)(Instance, const char*);
using PFN_EnumerateInstanceVersion = Result(HVK_CALL*)(std::uint32_t*);
using PFN_EnumerateInstanceExtensionProperties = Result(HVK_CALL*)(const char*, std::uint32_t*, ExtensionProperties*);
using PFN_CreateInstance = Result(HVK_CALL*)(const InstanceCreateInfo*, const void*, Instance*);
using PFN_DestroyInstance = void(HVK_CALL*)(Instance, const void*);
using PFN_EnumeratePhysicalDevices = Result(HVK_CALL*)(Instance, std::uint32_t*, PhysicalDevice*);
using PFN_GetPhysicalDeviceProperties = void(HVK_CALL*)(PhysicalDevice, PropsBuf*);
using PFN_GetPhysicalDeviceProperties2 = void(HVK_CALL*)(PhysicalDevice, Properties2*);
using PFN_EnumerateDeviceExtensionProperties = Result(HVK_CALL*)(PhysicalDevice, const char*, std::uint32_t*,
                                                                  ExtensionProperties*);
using PFN_GetPhysicalDeviceQueueFamilyProperties = void(HVK_CALL*)(PhysicalDevice, std::uint32_t*,
                                                                    QueueFamilyProperties*);

} // namespace hybrid::vk
