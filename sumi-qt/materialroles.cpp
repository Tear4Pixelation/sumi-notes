#include "materialroles.h"

#include <memory>

#include "colorspec2025.h"
#include "cpp/cam/hct.h"
#include "cpp/dynamiccolor/dynamic_scheme.h"
#include "cpp/scheme/scheme_content.h"
#include "cpp/scheme/scheme_expressive.h"
#include "cpp/scheme/scheme_fidelity.h"
#include "cpp/scheme/scheme_fruit_salad.h"
#include "cpp/scheme/scheme_monochrome.h"
#include "cpp/scheme/scheme_neutral.h"
#include "cpp/scheme/scheme_rainbow.h"
#include "cpp/scheme/scheme_tonal_spot.h"
#include "cpp/scheme/scheme_vibrant.h"

namespace mcu = material_color_utilities;

namespace sumi {

static std::unique_ptr<mcu::DynamicScheme> makeScheme2021(mcu::Hct source, mcu::Variant variant, bool dark,
    double contrast)
{
  switch(variant) {
  case mcu::Variant::kMonochrome: return std::make_unique<mcu::SchemeMonochrome>(source, dark, contrast);
  case mcu::Variant::kNeutral: return std::make_unique<mcu::SchemeNeutral>(source, dark, contrast);
  case mcu::Variant::kVibrant: return std::make_unique<mcu::SchemeVibrant>(source, dark, contrast);
  case mcu::Variant::kExpressive: return std::make_unique<mcu::SchemeExpressive>(source, dark, contrast);
  case mcu::Variant::kFidelity: return std::make_unique<mcu::SchemeFidelity>(source, dark, contrast);
  case mcu::Variant::kContent: return std::make_unique<mcu::SchemeContent>(source, dark, contrast);
  case mcu::Variant::kRainbow: return std::make_unique<mcu::SchemeRainbow>(source, dark, contrast);
  case mcu::Variant::kFruitSalad: return std::make_unique<mcu::SchemeFruitSalad>(source, dark, contrast);
  case mcu::Variant::kTonalSpot:
  default: return std::make_unique<mcu::SchemeTonalSpot>(source, dark, contrast);
  }
}

RoleColors materialRoleColors(uint32_t seed, mcu::Variant variant, bool dark, double contrast, ColorSpec spec)
{
  const mcu::Hct source(seed | 0xFF000000u);
  if(spec == ColorSpec::Spec2025 && spec2025HasVariant(variant))
    return roleColors2025(makeScheme2025(source, variant, dark, contrast));

  const std::unique_ptr<mcu::DynamicScheme> scheme = makeScheme2021(source, variant, dark, contrast);
  return RoleColors{{
#define SUMI_ROLE_GET(name, libraryName) scheme->Get##libraryName(),
    SUMI_MATERIAL_ROLES(SUMI_ROLE_GET)
#undef SUMI_ROLE_GET
  }};
}

}  // namespace sumi
