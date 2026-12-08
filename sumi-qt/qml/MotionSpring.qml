import QtQuick

// A value driven by an M3 motion-scheme spring (stiffness, damping ratio; mass 1), the way Compose's
//  spring() animates: set `target` and `value` follows, keeping its velocity when the target changes
//  mid-flight.  Qt's SpringAnimation takes other parameters (a pull and a damping per frame step), so the
//  scheme's numbers (Tokens.*Stiffness / *Damping, from androidx ExpressiveMotionTokens) are integrated
//  here instead.  An underdamped spring (ratio < 1) overshoots its target, as in Compose.
Item {
    id: spring

    property real target: 0
    property real value: 0
    property real velocity: 0
    property real stiffness: Tokens.fastSpatialStiffness
    property real dampingRatio: Tokens.fastSpatialDamping
    // settles once nearer than this, and (with settleOnSpeed) slower than ten times it per second; Compose's
    //  visibilityThreshold
    property real threshold: 0.001
    property bool settleOnSpeed: true
    readonly property bool running: frames.running

    // jump without animating
    function snapTo(newValue) {
        frames.stop()
        target = newValue
        value = newValue
        velocity = 0
    }

    visible: false
    onTargetChanged: if (target !== value || velocity !== 0) frames.start()

    FrameAnimation {
        id: frames
        onTriggered: {
            // fixed small steps: stable for the stiffest spring (fastEffects, 3800) at any frame rate
            const damping = 2 * spring.dampingRatio * Math.sqrt(spring.stiffness)
            let position = spring.value
            let speed = spring.velocity
            let remaining = Math.min(frameTime, 0.064)
            while (remaining > 0) {
                const step = Math.min(remaining, 0.004)
                const acceleration = -spring.stiffness * (position - spring.target) - damping * speed
                speed += acceleration * step
                position += speed * step
                remaining -= step
            }
            if (Math.abs(position - spring.target) < spring.threshold
                    && (!spring.settleOnSpeed || Math.abs(speed) < spring.threshold * 10)) {
                position = spring.target
                speed = 0
                stop()
            }
            spring.velocity = speed
            spring.value = position
        }
    }
}
