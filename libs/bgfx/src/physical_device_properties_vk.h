/*
 * Copyright 2011-2026 Branimir Karadzic. All rights reserved.
 * License: https://github.com/bkaradzic/bgfx/blob/master/LICENSE
 */

#ifndef BGFX_PHYSICAL_DEVICE_PROPERTIES_VK_H_HEADER_GUARD
#define BGFX_PHYSICAL_DEVICE_PROPERTIES_VK_H_HEADER_GUARD

#include <stddef.h>
#include "../3rdparty/khronos/vulkan-local/vulkan_core.h"

namespace bgfx { namespace vk
{
	// pNext chain for vkGetPhysicalDeviceProperties2. A struct may only be
	// chained when the device exposes its extension
	// (VUID-VkPhysicalDeviceProperties2-pNext-pNext). Most drivers ignore an
	// unknown struct, but strict decoders do not: the Android emulator's
	// gfxstream aborts the whole emulator on
	// VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADING_RATE_PROPERTIES_KHR
	// (labelle-toolkit/labelle-bgfx#323). Upstream bgfx chains it
	// unconditionally (renderer_vk.cpp, RendererContextVK::init).
	struct PhysicalDevicePropertiesChainVK
	{
		static void* build(bool _fragmentShadingRateSupported, VkPhysicalDeviceFragmentShadingRatePropertiesKHR& _fragmentShadingRate)
		{
			return _fragmentShadingRateSupported
				? &_fragmentShadingRate
				: NULL
				;
		}
	};

} /* namespace vk */ } // namespace bgfx

#endif // BGFX_PHYSICAL_DEVICE_PROPERTIES_VK_H_HEADER_GUARD
