# Third-party components

The original code in this repository does not change the licenses of its dependencies. Preserve the notices below when distributing a module. Complete version pins and download checksums are in `dependencies.json`.

| Component | Pinned source / artifact | Upstream license |
| --- | --- | --- |
| LSPlant | [d8b5d1dbb664abc606644036822e4bb64547edf6](https://github.com/LSPosed/LSPlant/tree/d8b5d1dbb664abc606644036822e4bb64547edf6) | LGPL 3.0; LSPosed Developers |
| DexBuilder | [ac7fb2230954ee311808bad469b0db501f31bfb8](https://github.com/LSPosed/DexBuilder/tree/ac7fb2230954ee311808bad469b0db501f31bfb8) | Upstream LICENSE: LGPL 3.0; preserve its historical AGPL and AOSP Apache notices in source headers |
| parallel-hashmap | [0cd57d29a959256ed66b2afdd1009928fc625d09](https://github.com/greg7mdp/parallel-hashmap/tree/0cd57d29a959256ed66b2afdd1009928fc625d09) | Apache 2.0 |
| Dobby | `io.github.vvb2060.ndk:dobby:1.2`; [Android packaging source](https://github.com/vvb2060/dobby-android/tree/84fb8e293cf9bcf46a8fd3fa394561c7b8c244b5), [Dobby source](https://github.com/LSPosed/Dobby/tree/edb2af1216313cf6c0d6771be2b279c1db573faf) | Apache 2.0 |
| AndKittyInjector | [9ece8bc0f05344ab23e882a38728ab91f70bfed0](https://github.com/MJx0/AndKittyInjector/tree/9ece8bc0f05344ab23e882a38728ab91f70bfed0) | MIT; MJ |
| KittyMemoryEx | [be4cdc9a79e3e1b93357e8d30608e84a3518f5d3](https://github.com/MJx0/KittyMemoryEx/tree/be4cdc9a79e3e1b93357e8d30608e84a3518f5d3) | MIT; MJ |
| Android NDK static C++ runtime | NDK `29.0.14206865` | LLVM / libc++ and the notices shipped with the NDK |

The build fetches the selected LSPlant and injector source trees with their pinned submodules. Their original copyright and license headers remain intact. Dobby is consumed as the checksum-verified static Prefab archive used by LSPlant's upstream test build. No changes to these third-party components are required by this project.

License texts are in `third_party/licenses/` and are copied to `module/licenses/` by the build. Source and build instructions are provided alongside the module so its native components can be rebuilt and relinked. No OEM APK, Google APK, device firmware, or pulled device data is distributed here.
