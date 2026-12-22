#pragma once

#include <QColor>
#include <QObject>
#include <QtQml/qqmlregistration.h>

#include "materialroles.h"

// Material 3 color roles, generated from a seed color by materialroles.h (2025 color spec; that header also
//  has the switch back to 2021): every role as a QColor property, all recomputed when the seed, the
//  brightness, the variant or the contrast changes.  The UI takes its colors from these roles only
//  (Tokens.qml maps components onto them), so a change of spec changes values, not names.
// The "on" roles keep their Material names here; QML reads a C++ property called onX fine, it is only a
//  property *declared* in QML with such a name that is taken for a signal handler.
class MaterialColors : public QObject
{
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON

  Q_PROPERTY(QColor seed READ seed WRITE setSeed NOTIFY inputsChanged)
  Q_PROPERTY(bool dark READ dark WRITE setDark NOTIFY inputsChanged)
  Q_PROPERTY(int variant READ variant WRITE setVariant NOTIFY inputsChanged)
  Q_PROPERTY(qreal contrast READ contrast WRITE setContrast NOTIFY inputsChanged)

#define SUMI_ROLE_PROPERTY(name, libraryName) Q_PROPERTY(QColor name MEMBER m_##name NOTIFY colorsChanged)
  SUMI_MATERIAL_ROLES(SUMI_ROLE_PROPERTY)
#undef SUMI_ROLE_PROPERTY
  // the surfaceDim role of both schemes, whatever `dark` is: the canvas around the pages needs the dark one while
  //  Invert Colors is on in the light theme (Tokens.canvasDark, SumiHost::setCanvasBackground)
  Q_PROPERTY(QColor surfaceDimOfDark MEMBER m_surfaceDimOfDark NOTIFY colorsChanged)
  Q_PROPERTY(QColor surfaceDimOfLight MEMBER m_surfaceDimOfLight NOTIFY colorsChanged)

public:
  // material_color_utilities::Variant, in its order
  enum Variant { Monochrome = 0, Neutral, TonalSpot, Vibrant, Expressive, Fidelity, Content, Rainbow, FruitSalad };
  Q_ENUM(Variant)

  explicit MaterialColors(QObject* parent = nullptr);

  QColor seed() const { return m_seed; }
  void setSeed(const QColor& seed);
  bool dark() const { return m_dark; }
  void setDark(bool dark);
  int variant() const { return m_variant; }
  void setVariant(int variant);
  qreal contrast() const { return m_contrast; }
  void setContrast(qreal contrast);

signals:
  void inputsChanged();
  void colorsChanged();

private:
  void regenerate();

  // seed: Sumi's accent (theme.cpp --checked) until the seed is decided (document theme or fixed app color)
  QColor m_seed = QColor(0x2E, 0xA3, 0xCF);
  bool m_dark = true;  // the core's default uiTheme is the dark one
  int m_variant = TonalSpot;  // Material's default
  qreal m_contrast = 0;
  QColor m_surfaceDimOfDark, m_surfaceDimOfLight;

#define SUMI_ROLE_MEMBER(name, libraryName) QColor m_##name;
  SUMI_MATERIAL_ROLES(SUMI_ROLE_MEMBER)
#undef SUMI_ROLE_MEMBER
};
