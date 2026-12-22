/*
 * Copyright 2025 Google LLC
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *
 * MODIFIED for Sumi: translated to C++ from the TypeScript sources of material-color-utilities
 * (typescript/dynamiccolor/color_spec_2025.ts, dynamic_scheme.ts and dynamic_color.ts), restructured, and
 * reduced to the "phone" platform. See docs/agent/material-colors.md.
 */
#pragma once

#include "cpp/cam/hct.h"
#include "cpp/dynamiccolor/dynamic_scheme.h"
#include "materialroles.h"

namespace sumi {

// Neutral, TonalSpot, Vibrant and Expressive; the 2025 spec leaves the other variants at 2021
bool spec2025HasVariant(material_color_utilities::Variant variant);

// The library's scheme struct filled with the 2025 palettes.  Do not call its Get...() methods: they
//  apply the 2021 rules to these palettes; roleColors2025() is the 2025 counterpart.
material_color_utilities::DynamicScheme makeScheme2025(const material_color_utilities::Hct& source,
    material_color_utilities::Variant variant, bool dark, double contrast);

RoleColors roleColors2025(const material_color_utilities::DynamicScheme& scheme);

}  // namespace sumi
