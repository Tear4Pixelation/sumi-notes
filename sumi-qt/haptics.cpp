#include "haptics.h"
#include <QtGlobal>
#include <QDebug>
#ifdef Q_OS_IOS
#include "ios/iosplatform.h"
#endif

static bool hapticsEnabled = true;
static bool hapticsLogging = qEnvironmentVariableIntValue("SUMI_HAPTICS_LOG") != 0;

void Haptics::setEnabled(bool enabled) { hapticsEnabled = enabled; }
bool Haptics::enabled() { return hapticsEnabled; }
void Haptics::setLogging(bool logging) { hapticsLogging = hapticsLogging || logging; }

void Haptics::fire(const QString& reason)
{
  if(!hapticsEnabled)
    return;
  if(hapticsLogging)
    qInfo("haptic: %s", qPrintable(reason));
#if defined(Q_OS_IOS)
  iosHapticTick();
#elif defined(Q_OS_ANDROID)
  // TODO: no Android Qt build exists yet.  When it does: QJniObject of the activity's window decor view,
  //  performHapticFeedback(HapticFeedbackConstants.CLOCK_TICK) (needs no VIBRATE permission), or Vibrator
  //  .vibrate(VibrationEffect.createPredefined(EFFECT_TICK)) on API 29+.
#endif
}
