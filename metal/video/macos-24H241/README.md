# How macOS 24H241 registers a VideoToolbox decoder (census, CPU only)

Read 2026-12-10 on Isaac's Mac (15.8.3, 24H241, x86_64) without sudo. Facts and names only; no Apple file copied.

| file | what |
|---|---|
| `VideoToolbox.exports.txt` | the 1307 exports of VideoToolbox (`dyld_info -exports`; the framework lives only in the dyld shared cache) |
| `plugins.json` | every bundle in /System/Library/Video/Plug-Ins, /Library/Video/Plug-Ins and /Library/Video/Professional Video Workflow Plug-Ins, with its `CMClassImplementations` (made by `census.py`) |
| `xpc-services.txt` | XPCService keys, entitlements and resources of VTDecoderXPCService(.Zonto) |

## Registration

- **Bundle registration.** A decoder is a `BNDL` whose Info.plist has `CMClassImplementations`. Each entry has these keys:
  - `CMClassID` = `com.apple.videotoolbox.videodecoder` (or `.videoencoder`);
  - `CMClassImplementationID`, `CMClassImplementationName`, `CMManufacturer` and `CMExecutableArchitectures`;
  - `CMFactoryFunction`, the exported C symbol `<X>_CreateInstance`;
  - `CMMatchingInfo`, which holds `VTCodecType` (a FourCC or a list), `VTIsHardwareAccelerated`, `VTRating` and `VTInstanceLimit`, plus `VTSupportedProfileArray` and `VTPerProfileDetails` for encoders;
  - `CMDependencies.IORegistryRequiredKey`, an IORegistry property that must exist for the decoder to be offered. For example, `IOGVAHEVCDecode` and `IOGVAXDecode` gate AppleGVA (the Intel/AMD path), `IOAVDHEVCDecodeCapabilities` gates AVD (Apple silicon), and `IOProResHWDecode` and `IOAfterburnerProResDecode` gate ProRes.
- **Runtime registration** (exports): `VTRegisterVideoDecoder`, `VTRegisterVideoDecoderWithInfo`, `VTRegisterVideoDecoderBundleDirectory`, `VTRegisterProfessionalVideoWorkflowVideoDecoders`, `VTRegisterSupplementalVideoDecoderIfAvailable` and their encoder twins. The GPU-selection keys are `kVTVideoDecoderInfo_DecoderMetalRegistryID`, `kVTVideoDecoderInfo_IORegistryCapabilitiesKey`, `kVTVideoDecoderSpecification_{Preferred,Required}DecoderGPURegistryID` and `kVTVideoDecoderList_GPURegistryID`.
- **Hardware decoders today.** No hardware decoder on this Mac has its IORegistry key, because there is no AMD, Intel or AVD hardware: the RTX 5050 gets software AV1/H.264/HEVC only. /Library/Video/Plug-Ins is empty.

## VTDecoderXPCService (where hardware decoders run)

- **Services.** `com.apple.coremedia.videodecoder`, plus a twin named `VTDecoderXPCServiceZonto`.
- **Linked libraries.** It links only VideoToolbox, Foundation, libobjc and libSystem, so the plug-ins are loaded by VideoToolbox inside it.
- **Entitlements.** It has `com.apple.private.codec-registry`, `com.apple.private.proreshw`, `com.apple.security.cs.disable-library-validation` and `hardened-process`. Disabling library validation means it can load a third-party bundle that is not signed by Apple.
- **Sandbox** (`Resources/VTDecoderSandboxProfile.sb`), deny by default:
  - **File reads.** It may read /System, /usr/share, /Library/Video/Plug-Ins and /Library/Video/Professional Video Workflow Plug-Ins.
  - **Graphics.** It includes `(system-graphics)`.
  - **IOKit.** `iokit-open` is allowed only for these user-client classes: AppleAVDUserClient, AppleProResUserClient, AppleJPEGDriverUserClient, com_apple_AthenaUserClient, AppleAfterburnerUserClient and AppleVideoToolboxParavirtualizationUserClient.
  - **Consequence for NVDEC.** An NVDEC decoder that opens XnuNvgRMT or NVGA's own user clients from this service would be refused, except where `(system-graphics)` already admits the IOAccelerator family's user clients. This has to be measured on K1.
