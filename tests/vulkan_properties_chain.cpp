#include "../libs/bgfx/src/physical_device_properties_vk.h"
#include <stdio.h>
#include <stdlib.h>

#define CHECK(_condition) do { if (!(_condition)) { fprintf(stderr, "line %d: %s\n", __LINE__, #_condition); abort(); } } while (0)
using bgfx::vk::PhysicalDevicePropertiesChainVK;

// A strict vkGetPhysicalDeviceProperties2, like the Android emulator's
// gfxstream decoder: any chained struct whose extension the device does not
// expose is fatal. It fills the shading-rate struct only when it is chained.
static bool s_deviceHasFragmentShadingRate;

static bool strictGetProperties2(VkPhysicalDeviceProperties2& _properties)
{
	_properties.properties.vendorID = 0x1234;
	for (VkBaseOutStructure* next = (VkBaseOutStructure*)_properties.pNext; NULL != next; next = next->pNext)
	{
		if (VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADING_RATE_PROPERTIES_KHR != next->sType
		|| !s_deviceHasFragmentShadingRate)
		{
			return false;
		}
		((VkPhysicalDeviceFragmentShadingRatePropertiesKHR*)next)->maxFragmentSize = { 4, 4 };
	}
	return true;
}

static void query(bool _supported, VkPhysicalDeviceFragmentShadingRatePropertiesKHR& _fragmentShadingRate, VkPhysicalDeviceProperties2& _properties)
{
	s_deviceHasFragmentShadingRate = _supported;
	_fragmentShadingRate = {};
	_fragmentShadingRate.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADING_RATE_PROPERTIES_KHR;
	_properties = {};
	_properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
	_properties.pNext = PhysicalDevicePropertiesChainVK::build(_supported, _fragmentShadingRate);
	CHECK(strictGetProperties2(_properties));
	CHECK(_properties.properties.vendorID == 0x1234);
}

int main()
{
	VkPhysicalDeviceFragmentShadingRatePropertiesKHR fragmentShadingRate;
	VkPhysicalDeviceProperties2 properties;

	// Device without VK_KHR_fragment_shading_rate (Android emulator): nothing
	// chained, and the struct stays zeroed (renderer_vk reads it only when the
	// extension is supported).
	query(false, fragmentShadingRate, properties);
	CHECK(NULL == properties.pNext);
	CHECK(0 == fragmentShadingRate.maxFragmentSize.width && 0 == fragmentShadingRate.maxFragmentSize.height);

	// Device with the extension: chained and filled.
	query(true, fragmentShadingRate, properties);
	CHECK(&fragmentShadingRate == properties.pNext);
	CHECK(4 == fragmentShadingRate.maxFragmentSize.width && 4 == fragmentShadingRate.maxFragmentSize.height);

	// The unconditional upstream chain is what a strict decoder rejects.
	s_deviceHasFragmentShadingRate = false;
	properties.pNext = &fragmentShadingRate;
	CHECK(!strictGetProperties2(properties));

	puts("PASS properties2 chain: shading-rate struct chained only with VK_KHR_fragment_shading_rate (strict decoder accepts both cases)");
}
