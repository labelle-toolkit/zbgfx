/*
 * Copyright 2011-2026 Branimir Karadzic. All rights reserved.
 * License: https://github.com/bkaradzic/bgfx/blob/master/LICENSE
 */

#ifndef BGFX_SWAPCHAIN_MSAA_VK_H_HEADER_GUARD
#define BGFX_SWAPCHAIN_MSAA_VK_H_HEADER_GUARD

#include <stdint.h>
#include "../3rdparty/khronos/vulkan-local/vulkan_core.h"

namespace bgfx { namespace vk
{
	// The swap chain's MSAA sample count, checked against the exact surface
	// format (labelle-toolkit/labelle-bgfx#268). bgfx's MSAA table (s_msaa)
	// only reflects the device-wide framebuffer limits; the format the
	// swap chain's MSAA color image uses (its linear or sRGB variant) can
	// support fewer samples. `_samples[ii]` is the table's sample-count bit at
	// index ii, `_index` the requested index, `_supported` the format's
	// VkImageFormatProperties::sampleCounts. Returns the highest index at or
	// below `_index` whose count the format supports; index 0 is one sample.
	struct SwapChainMsaaVK
	{
		static uint32_t select(const VkSampleCountFlags* _samples, uint32_t _index, VkSampleCountFlags _supported)
		{
			uint32_t index = _index;

			while (0 < index
			&&     0 == (_samples[index] & _supported) )
			{
				--index;
			}

			return index;
		}
	};

} /* namespace vk */ } // namespace bgfx

#endif // BGFX_SWAPCHAIN_MSAA_VK_H_HEADER_GUARD
