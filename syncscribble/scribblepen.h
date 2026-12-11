#pragma once

#include <cmath>
#include "basics.h"
#include "ulib/painter.h"
#include "centeroffset.h"

class ScribblePen
{
public:
  Color color;
  Dim width;
  Dim wRatio;  // (maxwidth - minwidth)/maxwidth
  Dim prParam;
  Dim spdMax;
  Dim dirAngle;
  Dim dash, gap;
  // a chisel's fixed nib angle in degrees, counterclockwise from the page's horizontal as seen: 90 is the
  //  upright nib every chisel had before it could be set (bit for bit the same outline), 45 the classic `/`
  //  broad edge.  Kept in [0, 180) (u and -u are one nib).  Used while TIP_TILT is off, and by a tilted pen
  //  wherever the stylus gives no tilt.  Not a constructor argument: every pen starts upright.  Saved in
  //  toolModes after everything an older build reads (ScribbleMode::saveModes, "nib" section)
  //  (docs/agent/pen-and-tools.md "Tilt the chisel" / "Custom nib angle")
  static constexpr Dim UPRIGHT_NIB_ANGLE = 90;
  Dim nibAngle = UPRIGHT_NIB_ANGLE;

  unsigned int flags;
  // existing numerical values must NOT be changed - flags is serialized to config file when saving pen
  // LINE_DRAWING ("Draw Lines"): the pen draws the Line shape tool's editable line shape in its own color
  //  and width (ScribbleArea::drawLinesGesture)
  static constexpr unsigned int DRAW_UNDER = 0x1, SNAP_TO_GRID = 0x2, LINE_DRAWING = 0x4, EPHEMERAL = 0x8,
      WIDTH_PR = 0x10, WIDTH_SPEED = 0x20, WIDTH_DIR = 0x40, WIDTH_MASK = 0xF0, //WIDTH_LINPR = 0x80,
      TIP_FLAT = 0x100, TIP_ROUND = 0x200, TIP_CHISEL = 0x400, TIP_MASK = 0xF00,
      // width is a multiple of the page's line height instead of an absolute size (text marker); see
      //  ScribbleArea::resolvedPen(), which is the only place the multiplication is done
      WIDTH_RELATIVE = 0x1000,
      // draws a straight horizontal stroke through the vertical centre of the ruled line the press lands
      //  in (text marker): one segment from the press to the pen, at fixed pressure, with no filters
      CENTER_ON_LINE = 0x2000,
      // the Tape tool's pen (docs/agent/tape.md): a press lays a strip of tape instead of drawing a stroke
      TAPE = 0x4000,
      // Tilt the chisel: a TIP_CHISEL pen's nib turns with the stylus' tilt (azimuth) per point instead of
      //  standing upright; ignored by the other tips and wherever the device reports no tilt
      //  (FilledStrokeBuilder::nibAxis, docs/agent/pen-and-tools.md "Tilt the chisel")
      TIP_TILT = 0x8000;
  // bits 16-23 (CenterOffset::MASK) hold the Center on Line offset - not a flag

  ScribblePen(Color c, Dim w, unsigned int _flags = 0, Dim wr = 0, Dim pr = 0, Dim spd = 0, Dim angle = 0, Dim _dash = 0, Dim _gap = 0)
      : color(c), width(w), wRatio(wr), prParam(pr), spdMax(spd), dirAngle(angle), dash(_dash), gap(_gap), flags(_flags) {}

  // Member by member, never memcmp: the class has padding (after color and after flags) that copies and
  //  temporaries leave holding garbage, so memcmp called identical pens different.  That silently
  //  disabled PenToolbar::setPen()'s early-out (the whole pen toolbar was rewritten after every stroke)
  //  and the old saved-pen list's dedupe.  A new member must be added here.
  bool operator==(const ScribblePen& b) const
  {
    return color == b.color && width == b.width && wRatio == b.wRatio && prParam == b.prParam
        && spdMax == b.spdMax && dirAngle == b.dirAngle && dash == b.dash && gap == b.gap && nibAngle == b.nibAngle
        && flags == b.flags;
  }

  // Center on Line offset, -1..1 (centeroffset.h): stored in flags bits 16-23, so it is saved and compared
  //  with the rest of the pen
  Dim centerOffset() const { return CenterOffset::unpack(flags); }
  void setCenterOffset(Dim offset) { flags = (flags & ~CenterOffset::MASK) | CenterOffset::pack(offset); }

  // any angle into [0, 180): a nib turned half a turn is the same nib; not a number keeps the upright one
  static Dim normalizedNibAngle(Dim degrees)
  {
    if(!std::isfinite(degrees))
      return UPRIGHT_NIB_ANGLE;
    Dim wrapped = std::fmod(degrees, Dim(180));
    return wrapped < 0 ? wrapped + 180 : wrapped;
  }
  void setNibAngle(Dim degrees) { nibAngle = normalizedNibAngle(degrees); }

  bool hasFlag(unsigned int flag) const { return (flags & flag) == flag; }
  void setFlag(unsigned int flag, bool value) { if(value) flags |= flag; else flags &= ~flag; }
  void clearAndSet(unsigned int clearflag, unsigned int setflag) { flags = (flags & ~clearflag) | setflag; }
  bool hasVarWidth() const { return flags & WIDTH_MASK; }
  bool usesPressure() const { return hasFlag(WIDTH_PR); }

  // Pressure sensitivity as the user sees it: how much thinner the lightest touch draws than a full press,
  //  as a fraction of the width - wRatio, read as 0 for a pen that ignores pressure.  wRatio is shared with
  //  the speed and direction variants, so a fountain pen's direction range moves with it; 0 turns pressure
  //  off but leaves wRatio alone when another variant still needs it.
  Dim pressureSensitivity() const { return usesPressure() ? wRatio : 0; }
  void setPressureSensitivity(Dim amount)
  {
    amount = std::min(std::max(amount, Dim(0)), Dim(1));
    if(amount <= 0) {
      setFlag(WIDTH_PR, false);
      if(!hasVarWidth())
        wRatio = 0;
      return;
    }
    setFlag(WIDTH_PR, true);
    wRatio = amount;
    if(prParam == 0)
      prParam = 2;  // the default pens' curve; 0 would make the width ignore pressure entirely
  }

  // Line style.  What is stored - on a pen as dash/gap, on a path as stroke-dasharray - is the absolute
  //  pattern; the style is derived from it by measuring against the width, never stored, so a pattern
  //  written by anything else still reads as one of the three.  Dashes are sized in widths so that a
  //  thicker line gets a proportionally longer pattern.  A dot is a dash a tenth of a width long drawn
  //  with a round cap: a zero-length dash has no direction, and nanovg merges its two points and draws
  //  nothing.
  enum DashStyle { DASH_MIXED = -1, DASH_SOLID = 0, DASH_DASHED = 1, DASH_DOTTED = 2 };
  static int dashStyleOf(Dim dash, Dim gap, Dim width)
  {
    if(dash <= 0 && gap <= 0)
      return DASH_SOLID;
    return width > 0 && dash < 0.5*width ? DASH_DOTTED : DASH_DASHED;
  }
  static void dashFor(int style, Dim width, Dim* dash, Dim* gap)
  {
    *dash = style == DASH_DASHED ? 3*width : (style == DASH_DOTTED ? 0.1*width : 0);
    *gap = style == DASH_DASHED ? 3*width : (style == DASH_DOTTED ? 2*width : 0);
  }
  int dashStyle() const { return dashStyleOf(dash, gap, width); }
  void setDashStyle(int style) { dashFor(style, width, &dash, &gap); }

  Rect getBBox() const
  {
    Dim hw = 0.75*0.5*width;  //pressureparam > 0 ? 0.5*width * (1 - pow(1 - 0.66, pressureparam)) : 0.5*width;
    return Rect::ltrb(-hw, -hw, hw, hw);
  }
};
