#pragma once

// Synthetic touch screen input for testing the touch path where no touch screen exists (the agent display:
//  cage's headless output has no touch seat).  Debug builds only (SUMI_TOUCHTEST, not in a Release build),
//  and only when the environment names a command file: SUMI_TOUCHTEST=/path/to/file.  The file is polled;
//  when it appears it is read, deleted and its lines run in order.  Each event enters Qt where a platform
//  plugin hands it a real screen's touch (QWindowSystemInterface::handleTouchEvent, as xcb does for XI2), so
//  the window event filter, delivery and SumiCanvas::touchInput see what a real screen would give them.
//
// Lines (coordinates in window logical px):
//   down ID X Y ; move ID X Y ; up ID     one touch event; ';' joins several fingers into the same event,
//                                         fingers not named are sent as stationary
//   wait MS                               pause before the next line
//   cancel                                QEvent::TouchCancel for every finger down
//   device finger|pen                     the device later lines use: a finger touch screen, or a touch
//                                         screen whose pointer type is Pen (a stylus reported as touch)
//   tablet press|move|release|hover X Y   one QTabletEvent from a Stylus/Pen device ("touchtest pencil",
//                                         as Qt on iOS reports the Apple Pencil), via handleTabletEvent
//   tablet nosynth                        platform mouse synthesis off for tablet events, as the iOS plugin
//                                         sets it: Qt then makes the mouse only from an unaccepted tablet event
//   log TEXT                              printed to stderr ("touchtest: TEXT"), to line up with core logs
//   #...                                  comment

#if SUMI_TOUCHTEST
class QObject;
namespace TouchTest {
void startFromEnvironment(QObject* parent);
}
#endif
