/* SPDX-License-Identifier: GPL-3.0-only */
/* test_ngx: the device, queue and texture entry points nvg_ngx.c links against; the test never reaches them. */
#include <stdint.h>
void *nvg_device_caps(void*d){(void)d;return 0;} void *nvg_device_queue(void*d){(void)d;return 0;} uint32_t nvg_pq_family(void*p){(void)p;return 0;}
void *nvg_device_instance(void*d){(void)d;return 0;} void *nvg_device_physical(void*d){(void)d;return 0;} void *nvg_device_vk(void*d){(void)d;return 0;} void *nvg_device_gdpa(void*d){(void)d;return 0;}
void nvg_cmd_fail(void){} int nvg_cmd_point(void){return 0;} void *nvg_cb_vk(void*c){(void)c;return 0;} void nvg_cb_split_next(void){} void nvg_tex_pin(void){}
void nvg_texture_use(void){} void *nvg_texture_storage_view(void){return 0;} void *nvg_texture_sampled_view(void){return 0;}
int nvg_pq_wait_retired(void){return 0;} uint64_t nvg_pq_committed(void){return 0;}
