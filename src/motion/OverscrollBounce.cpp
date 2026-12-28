/*
 * Swiftify, a spotify player for desktop
 * Copyright (C) 2026  shred0s
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "motion/OverscrollBounce.h"

#include "app/Settings.h"

#include <QCoreApplication>
#include <QMatrix4x4>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <limits>

namespace swiftify {

namespace {

constexpr qreal kGive = 0.42;
constexpr qreal kStiffness = 15.5;
constexpr qreal kSpeedLimit = 8000;
constexpr qreal kFrame = 1.0 / 60;

qreal limited(qreal speed)
{
    return speed / (1 + std::abs(speed) / kSpeedLimit);
}

}

namespace overscroll {

qreal rubberBand(qreal pull, qreal length)
{
    if (length <= 0) {
        return 0;
    }
    return std::copysign((1 - 1 / (std::abs(pull) * kGive / length + 1)) * length, pull);
}

qreal pullBehind(qreal shift, qreal length)
{
    if (length <= 0) {
        return 0;
    }
    const qreal within = std::min(std::abs(shift), length * 0.95);
    return std::copysign(within / (length - within) * length / kGive, shift);
}

void Spring::advance(qreal seconds)
{
    const qreal before = shift;
    const qreal decay = std::exp(-kStiffness * seconds);
    const qreal pace = speed + kStiffness * shift;
    shift = (shift + pace * seconds) * decay;
    speed = (speed - kStiffness * pace * seconds) * decay;
    if (before * shift < 0 || (std::abs(shift) < 0.4 && std::abs(speed) < 12)) {
        *this = {};
    }
}

}

class ContentShift : public QQuickTransform {
public:
    using QQuickTransform::QQuickTransform;

    void setOffset(QPointF offset)
    {
        m_offset = offset;
        update();
    }

    void applyTo(QMatrix4x4 *matrix) const override { matrix->translate(float(m_offset.x()), float(m_offset.y())); }

private:
    QPointF m_offset;
};

void OverscrollBounce::Ticker::begin()
{
    if (state() == Running) {
        return;
    }
    m_last = -1;
    start();
    m_last = 0;
    m_sinceBegun.start();
}

void OverscrollBounce::Ticker::catchUp()
{
    if (state() == Running && m_last == 0) {
        m_tick(m_sinceBegun.restart() / 1000.0);
    }
}

void OverscrollBounce::Ticker::updateCurrentTime(int milliseconds)
{
    if (m_last < 0) {
        return;
    }
    const qreal passed = m_last == 0 ? m_sinceBegun.elapsed() : milliseconds - m_last;
    m_last = std::max(milliseconds, 1);
    m_tick(passed / 1000);
}

OverscrollBounce::OverscrollBounce(QObject *parent)
    : QObject(parent)
    , m_ticker([this](qreal seconds) { tick(seconds); })
{
    if (Settings *settings = Settings::instance()) {
        connect(settings, &Settings::reduceMotionChanged, this, &OverscrollBounce::apply);
        connect(settings, &Settings::performanceModeChanged, this, &OverscrollBounce::apply);
    }
}

OverscrollBounce::~OverscrollBounce()
{
    m_ticker.stop();
}

void OverscrollBounce::setTarget(QQuickItem *target)
{
    if (m_target == target) {
        return;
    }
    if (m_target) {
        m_target->removeEventFilter(this);
    }
    delete m_content;
    m_target = target;
    if (m_target) {
        m_target->installEventFilter(this);
        if (auto *content = m_target->property("contentItem").value<QQuickItem *>()) {
            m_content = new ContentShift(content);
            m_content->appendToItem(content);
        }
    }
    emit targetChanged();
    apply();
}

void OverscrollBounce::componentComplete()
{
    m_complete = true;
    apply();
}

void OverscrollBounce::apply()
{
    if (!m_complete || !m_target) {
        return;
    }
    const Settings *settings = Settings::instance();
    m_bounces = !(settings && (settings->reduceMotion() || settings->performanceMode()));
    m_target->setProperty("boundsBehavior", m_bounces ? QStringLiteral("DragAndOvershootBounds") : QStringLiteral("StopAtBounds"));
    if (!m_bounces) {
        m_ticker.stop();
        m_springs = {};
        m_held = {};
        show();
    }
}

bool OverscrollBounce::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() != QEvent::Wheel || watched != m_target || m_forwarding || !m_bounces
        || !m_target->property("interactive").toBool() || !scroll(static_cast<const QWheelEvent *>(event))) {
        return QObject::eventFilter(watched, event);
    }
    event->accept();
    return true;
}

bool OverscrollBounce::scroll(const QWheelEvent *event)
{
    switch (event->phase()) {
    case Qt::NoScrollPhase:
        return false;
    case Qt::ScrollEnd:
        letGo();
        return false;
    case Qt::ScrollBegin:
        m_travelled = {};
        m_speed = 0;
        m_lastTime = 0;
        m_carried = false;
        break;
    case Qt::ScrollUpdate:
        m_carried = false;
        break;
    case Qt::ScrollMomentum:
        if (m_carried) {
            m_ticker.catchUp();
            return true;
        }
        break;
    }

    const QPointF moved = event->pixelDelta();
    if (moved.isNull()) {
        return false;
    }
    m_travelled += QPointF(std::abs(moved.x()), std::abs(moved.y()));
    const Axis axis = m_travelled.x() > m_travelled.y() ? Across : Down;
    const qreal step = axis == Across ? moved.x() : moved.y();
    if (step == 0 || !flicks(axis)) {
        return false;
    }
    const qreal elapsed = m_lastTime == 0 ? kFrame : std::clamp(qreal(qint64(event->timestamp() - m_lastTime)) / 1000, 0.004, 0.05);
    m_lastTime = event->timestamp();
    m_speed = m_speed == 0 ? step / elapsed : (m_speed + step / elapsed) / 2;

    overscroll::Spring &spring = m_springs[axis];
    const qreal pull = overscroll::pullBehind(spring.shift, length(axis));
    qreal within = 0;
    qreal past = 0;
    if (pull == 0) {
        within = std::copysign(std::min(std::abs(step), roomFor(axis, step)), step);
        past = step - within;
        if (past == 0) {
            return false;
        }
    } else if ((pull + step) * pull > 0) {
        past = pull + step;
    } else {
        within = pull + step;
    }
    forward(event, axis, within);

    if (event->phase() == Qt::ScrollMomentum && past * step > 0) {
        m_carried = true;
        m_held[axis] = false;
        const qreal give = std::abs(pull) * kGive / std::max(1.0, length(axis)) + 1;
        spring.speed = limited(m_speed) * (pull == 0 ? 1 : kGive / (give * give));
        spring.advance(pull == 0 ? elapsed * past / step : elapsed);
        m_ticker.begin();
    } else {
        m_held[axis] = past != 0;
        spring = {overscroll::rubberBand(past, length(axis)), 0};
    }
    show();
    return true;
}

void OverscrollBounce::forward(const QWheelEvent *event, Axis axis, qreal step)
{
    const int pixels = qRound(step);
    if (pixels == 0) {
        return;
    }
    const QPoint moved = axis == Across ? QPoint(pixels, 0) : QPoint(0, pixels);
    QWheelEvent part(event->position(), event->globalPosition(), moved, moved, event->buttons(), event->modifiers(),
                     event->phase(), event->inverted(), event->source(), event->pointingDevice());
    part.setTimestamp(event->timestamp());
    m_forwarding = true;
    QCoreApplication::sendEvent(m_target, &part);
    m_forwarding = false;
}

void OverscrollBounce::letGo()
{
    m_held = {};
    if (!m_springs[Across].atRest() || !m_springs[Down].atRest()) {
        m_ticker.begin();
    }
}

void OverscrollBounce::tick(qreal seconds)
{
    bool moving = false;
    for (const Axis axis : {Across, Down}) {
        if (!m_held[axis] && !m_springs[axis].atRest()) {
            m_springs[axis].advance(seconds);
            moving = moving || !m_springs[axis].atRest();
        }
    }
    if (!moving) {
        m_ticker.stop();
    }
    show();
}

void OverscrollBounce::show()
{
    if (m_content) {
        m_content->setOffset(shift());
    }
    emit shiftChanged();
}

qreal OverscrollBounce::number(const char *name) const
{
    return m_target->property(name).toReal();
}

qreal OverscrollBounce::length(Axis axis) const
{
    return axis == Across ? m_target->width() : m_target->height();
}

bool OverscrollBounce::flicks(Axis axis) const
{
    enum { Automatic = 0, Horizontal = 1, Vertical = 2, IfNeeded = 12 };
    const int direction = m_target->property("flickableDirection").toInt();
    if (direction != Automatic && direction != IfNeeded) {
        return direction & (axis == Across ? Horizontal : Vertical);
    }
    return number(axis == Across ? "contentWidth" : "contentHeight") > length(axis);
}

qreal OverscrollBounce::roomFor(Axis axis, qreal step) const
{
    const bool across = axis == Across;
    const char *atEnd = step > 0 ? (across ? "atXBeginning" : "atYBeginning") : (across ? "atXEnd" : "atYEnd");
    if (m_target->property(atEnd).toBool()) {
        return 0;
    }
    constexpr qreal unknown = std::numeric_limits<qreal>::infinity();
    if (!m_target->property(across ? "movingHorizontally" : "movingVertically").toBool()) {
        return unknown;
    }
    const qreal position = number(across ? "contentX" : "contentY");
    const qreal origin = number(across ? "originX" : "originY");
    const qreal start = origin - number(across ? "leftMargin" : "topMargin");
    const qreal end = std::max(start, origin + number(across ? "contentWidth" : "contentHeight")
                                          + number(across ? "rightMargin" : "bottomMargin") - length(axis));
    const qreal room = step > 0 ? position - start : end - position;
    return room > 0 ? room : unknown;
}

}
