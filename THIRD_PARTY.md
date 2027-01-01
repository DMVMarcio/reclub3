# Third-Party Software of the Port

What `sdk/` brings has its own list, `sdk/THIRD_PARTY.txt`. This one covers what `src/`, `cmake/` and the texture packs add.

## AMD FidelityFX (FSR 1 and FSR 3.1)

`src/upscale/fsr1.cpp` is a port of FSR 1 to this renderer. The build downloads `amd_fidelityfx_dx12.dll` and its headers from
AMD's repository, https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK, release v1.1.4.

`third_party/fidelityfx` holds the upscaler and the frame generation of FSR 3.1 and what they need, for Direct3D 12 and Vulkan, from the FSR SDK
2.4.0 of the same repository, under the licence in its `license.txt`. Changed for this port: the time of each generated frame is free, and one
without an output is left out; storage images have the format of the picture behind them, which Vulkan asks for; the Vulkan backend takes memory of any
fitting kind where the kind it prefers is not there; contexts are larger where `wchar_t` has 32 bits, and ask for no alignment of their own.

Copyright (C) 2024 Advanced Micro Devices, Inc.

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files
(the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify,
merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE
FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

## NVIDIA DLSS

The build downloads the DLSS SDK, release v310.9.16, from NVIDIA's repository, https://github.com/NVIDIA/DLSS. It is under NVIDIA's
own licence, `LICENSE.txt` there, and none of its files are in this repository. `release.bat` leaves `nvngx_dlss.dll` out of the
package: a player who wants DLSS lets the launcher download that file, which it does from the same place
(`lib/Windows_x86_64/rel/`) once the player has accepted NVIDIA's licence, or puts it beside `MC3.exe` by hand. Without it the option
does not appear. The Linux version has `lib/libReClub3-ngx.so`, which is NVIDIA's `libnvsdk_ngx.a` alone, and its launcher downloads
`libnvidia-ngx-dlss.so.310.9.16` and `libnvidia-ngx-dlssg.so.310.9.16` from `lib/Linux_x86_64/rel/`. Configure with `-DMC3_WITH_DLSS=OFF` to build without any of it.

## NVIDIA Streamline

With Direct3D 12 DLSS's frame generation goes through Streamline 2.14.16, https://github.com/NVIDIA-RTX/Streamline. The build downloads its headers, which are
under the MIT licence. Its libraries (`sl.interposer.dll`, `sl.common.dll`, `sl.dlss_g.dll`, `sl.reflex.dll`, `sl.pcl.dll`) and
`nvngx_dlssg.dll`, the latter under the same licence of NVIDIA's as DLSS, are neither in this repository nor in the package: on an RTX 40 or 50
card the launcher gets them, once the player has accepted, from that release's own archive, and checks each by its SHA-256.

## miniz and stb_dxt

Built into `MC3.exe` for texture packs: miniz 3.1.0 (https://github.com/richgel999/miniz) reads `.zip` files, and stb_dxt 1.13 by Sean Barrett and
Fabian Giesen (https://github.com/nothings/stb, public domain) compresses images. miniz:

Copyright 2013-2014 RAD Game Tools and Valve Software
Copyright 2010-2014 Rich Geldreich and Tenacious Software LLC

All Rights Reserved.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.

## dr_libs and stb_vorbis

Built into `MC3.exe` to read the player's own songs: dr_mp3, dr_wav and dr_flac by David Reid (https://github.com/mackron/dr_libs, public domain or
MIT No Attribution) and stb_vorbis by Sean Barrett (https://github.com/nothings/stb, public domain or MIT). Taken under the public domain.

## Lua, cgltf, stb_image and stb_image_write

What mods' scripts and models are read with, built into `MC3.exe`; the build downloads them (`cmake/Modding.cmake`).

- Lua 5.4.7, https://www.lua.org. Copyright (C) 1994-2024 Lua.org, PUC-Rio, under the MIT licence. Its libraries for files, processes and modules are left out.
- cgltf 1.15, https://github.com/jkuhlmann/cgltf. Copyright (c) 2018-2021 Johannes Kuhlmann, under the MIT licence. It holds jsmn, Copyright (c) 2010
  Serge A. Zaitsev, under the same.
- stb_image and, in the Linux version, stb_image_write, by Sean Barrett (https://github.com/nothings/stb), public domain or MIT. Taken under the
  public domain.

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files
(the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify,
merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE
FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

## The Linux Version

- Its package holds clang and lld 20.1.8 of LLVM (https://llvm.org), built from its source by `tools/linux/toolchain.sh`, and `ReClub3` has LLVM's libc++,
  libc++abi and libunwind built in: Apache License 2.0 with LLVM Exceptions, `LLVM-LICENSE.txt` in the `compiler` folder.
- bcdec by Sergii Kudlai (https://github.com/iOrange/bcdec), public domain or MIT, reads compressed textures. Taken under the public domain.
- The system's own libcurl, where there is one, makes the downloads. It does not come with the port.

## Barlow

The letters of the launcher and the overlay (`src/menu/fonts/`, built into `MC3.exe`): Barlow and Barlow Condensed, Copyright 2017 The Barlow Project
Authors (https://github.com/jpt/barlow), under the SIL Open Font License 1.1, `OFL-Barlow.txt` beside them and in the package.

---

NVIDIA and DLSS are trademarks of NVIDIA Corporation. AMD and FidelityFX are trademarks of Advanced Micro Devices, Inc.
