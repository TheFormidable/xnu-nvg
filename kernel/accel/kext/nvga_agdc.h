// SPDX-License-Identifier: GPL-3.0-only
#pragma once
class IOService;
// The GPU's AppleGraphicsDeviceControl object, which IOPresentment needs to give the display a pipe (nvga_agdc.cpp).
void nvga_agdc_publish(IOService *framebuffer);
