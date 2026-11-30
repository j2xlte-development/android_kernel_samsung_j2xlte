/*
 * Copyright (C) 2010-2014 ARM Limited. All rights reserved.
 * 
 * This program is free software and is provided to you under the terms of the GNU General Public License version 2
 * as published by the Free Software Foundation, and any use by you of this program is subject to the terms of such GNU licence.
 * 
 * A copy of the licence is included with the program, and can also be obtained from Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 */

/**
 * @file mali_osk_mali.c
 * Implementation of the OS abstraction layer which is specific for the Mali kernel device driver
 */
#include <linux/kernel.h>
#include <asm/uaccess.h>
#include <linux/platform_device.h>
#include <linux/mali/mali_utgard.h>

#include "mali_osk_mali.h"
#include "mali_kernel_common.h" /* MALI_xxx macros */
#include "mali_osk.h"           /* kernel side OS functions */
#include "mali_kernel_linux.h"

#ifdef CONFIG_OF
#include <linux/of.h>
#include <linux/of_irq.h>
#include <linux/slab.h>

int _mali_get_pp_core_number(void)
{
	int pp_core_number;
	const char  propname[] = "mali_pp_core_number";
	struct device_node *np;

	np = of_find_matching_node(NULL, gpu_ids);
	of_property_read_u32( np, propname,&pp_core_number);
	return pp_core_number;
}

int _mali_get_description(const char**desc,int index)
{
	char* propname="reg-names";
	struct device_node *np;

	np = of_find_matching_node(NULL, gpu_ids);
	if(!np) {
		*desc=NULL;
		return -1;
	}
	return  of_property_read_string_index(np, propname,  index, desc);
}
#endif


#ifdef CONFIG_OF
static const struct mali_dt_subcore {
	u32 offset;
	const char *desc;
	const char *irq_name;
} mali_dt_subcores[] = {
	{ 0x00000, "Mali_GP",      "IRQGP" },
	{ 0x01000, "Mali_L2",      NULL },
	{ 0x02000, "Mali_PMU",     NULL },
	{ 0x03000, "Mali_GP_MMU",  "IRQGPMMU" },
	{ 0x04000, "Mali_PP0_MMU", "IRQPPMMU0" },
	{ 0x05000, "Mali_PP1_MMU", "IRQPPMMU1" },
	{ 0x06000, "Mali_PP2_MMU", "IRQPPMMU2" },
	{ 0x07000, "Mali_PP3_MMU", "IRQPPMMU3" },
	{ 0x08000, "Mali_PP0",     "IRQPP0" },
	{ 0x0A000, "Mali_PP1",     "IRQPP1" },
	{ 0x0C000, "Mali_PP2",     "IRQPP2" },
	{ 0x0E000, "Mali_PP3",     "IRQPP3" },
};

static _mali_osk_errcode_t mali_dt_find_unified_subcore(struct device_node *np,
		u32 base_address, u32 addr, _mali_osk_resource_t *res)
{
	int i;
	u32 offset = addr - base_address;

	for (i = 0; i < ARRAY_SIZE(mali_dt_subcores); i++) {
		const struct mali_dt_subcore *sc = &mali_dt_subcores[i];
		int irq_idx = -1;

		if (sc->offset != offset)
			continue;

		if (sc->irq_name) {
			irq_idx = of_property_match_string(np, "interrupt-names", sc->irq_name);
			if (irq_idx < 0)
				return _MALI_OSK_ERR_ITEM_NOT_FOUND;
		}

		if (res) {
			res->base = addr;
			res->description = sc->desc;
			res->irq = (irq_idx >= 0) ? irq_of_parse_and_map(np, irq_idx) : -1;
		}
		return _MALI_OSK_ERR_OK;
	}

	return _MALI_OSK_ERR_ITEM_NOT_FOUND;
}
#endif

_mali_osk_errcode_t _mali_osk_resource_find(u32 addr, _mali_osk_resource_t *res)
{
	int i;

#ifdef CONFIG_OF
	struct device_node *np;
	u32 base_address = _mali_osk_resource_base_address();
	np = mali_platform_device ? mali_platform_device->dev.of_node : NULL;
	if (!np)
		np = of_find_matching_node(NULL, gpu_ids);
#endif

	if (NULL == mali_platform_device) {
		/* Not connected to a device */
		return _MALI_OSK_ERR_ITEM_NOT_FOUND;
	}

	MALI_DEBUG_PRINT(2, ("%s, addr:%x\n", __FUNCTION__, addr));

	for (i = 0; i < mali_platform_device->num_resources; i++) {
		if (IORESOURCE_MEM == resource_type(&(mali_platform_device->resource[i])) &&
		    mali_platform_device->resource[i].start == addr) {
			if (NULL != res) {
				res->base = addr;
				res->description = mali_platform_device->resource[i].name;

#ifndef CONFIG_OF
				/* Any (optional) IRQ resource belonging to this resource will follow */
				if ((i + 1) < mali_platform_device->num_resources &&
				    IORESOURCE_IRQ == resource_type(&(mali_platform_device->resource[i + 1]))) {
					res->irq = mali_platform_device->resource[i + 1].start;
				} else {
					res->irq = -1;
				}
#else
				if ((np) && (addr!=(base_address + 0x02000))&&(addr!=(base_address + 0x01000))) {
					res->irq= irq_of_parse_and_map(np,0); //the index should be changed if the irq is not unique.
					}
				else {
					res->irq=-1;
					}
#endif
				MALI_DEBUG_PRINT(2, ("%s, res->base:%x,res->irq:%x\n", __FUNCTION__, res->base,res->irq));
			}
			return _MALI_OSK_ERR_OK;
		}
	}

#ifdef CONFIG_OF
	/*
	 * Handle SCX35L / j2xlte DT bindings that expose a single unified
	 * Mali-400 register window (reg = <0x60000000 0x10000>) plus
	 * interrupt-names instead of per-subcore reg entries.
	 */
	if (np && addr != base_address) {
		for (i = 0; i < mali_platform_device->num_resources; i++) {
			struct resource *r = &mali_platform_device->resource[i];

			if (IORESOURCE_MEM == resource_type(r) &&
			    resource_size(r) >= 0x10000 &&
			    addr >= r->start && addr <= r->end) {
				return mali_dt_find_unified_subcore(np, base_address, addr, res);
			}
		}
	}
#endif

	MALI_DEBUG_PRINT(2, ("%s,resource not found\n", __FUNCTION__));

	return _MALI_OSK_ERR_ITEM_NOT_FOUND;
}

u32 _mali_osk_resource_base_address(void)
{
	u32 lowest_addr = 0xFFFFFFFF;
	u32 ret = 0;

	if (NULL != mali_platform_device) {
		int i;
		for (i = 0; i < mali_platform_device->num_resources; i++) {
			if (mali_platform_device->resource[i].flags & IORESOURCE_MEM &&
			    mali_platform_device->resource[i].start < lowest_addr) {
				lowest_addr = mali_platform_device->resource[i].start;
				ret = lowest_addr;
			}
		}
	}
	MALI_DEBUG_PRINT(2, ("_mali_osk_resource_base_address,base addr: %x\n", ret));

	return ret;
}

_mali_osk_errcode_t _mali_osk_device_data_get(_mali_osk_device_data *data)
{
	MALI_DEBUG_ASSERT_POINTER(data);

	if (NULL != mali_platform_device) {
		struct mali_gpu_device_data *os_data = NULL;

		os_data = (struct mali_gpu_device_data *)mali_platform_device->dev.platform_data;
		if (NULL != os_data) {
			/* Copy data from OS dependant struct to Mali neutral struct (identical!) */
			BUILD_BUG_ON(sizeof(*os_data) != sizeof(*data));
			_mali_osk_memcpy(data, os_data, sizeof(*os_data));

			return _MALI_OSK_ERR_OK;
		}
		else
			MALI_DEBUG_PRINT(2, ("_mali_osk_device_data_get,platform_data is null \n"));
	}

	return _MALI_OSK_ERR_ITEM_NOT_FOUND;
}

mali_bool _mali_osk_shared_interrupts(void)
{
	u32 irqs[128];
	u32 i, j, irq, num_irqs_found = 0;

	MALI_DEBUG_ASSERT_POINTER(mali_platform_device);
	MALI_DEBUG_ASSERT(128 >= mali_platform_device->num_resources);

	for (i = 0; i < mali_platform_device->num_resources; i++) {
		if (IORESOURCE_IRQ & mali_platform_device->resource[i].flags) {
			irq = mali_platform_device->resource[i].start;

			for (j = 0; j < num_irqs_found; ++j) {
				if (irq == irqs[j]) {
					return MALI_TRUE;
				}
			}

			irqs[num_irqs_found++] = irq;
		}
	}

	MALI_DEBUG_PRINT(2, ("_mali_osk_shared_interrupts, no irq \n"));
	return MALI_FALSE;
}
