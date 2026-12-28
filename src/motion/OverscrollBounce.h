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

#pragma once

#include <QAbstractAnimation>
#include <QElapsedTimer>
#include <QObject>
#include <QPointF>
#include <QPointer>
#include <QQmlParserStatus>
#include <QQuickItem>
#include <QtQml/qqmlregistration.h>

#include <array>
#include <functional>

class QWheelEvent;

namespace swiftify {

class ContentShift;

namespace overscroll {

qreal rubberBand(qreal pull, qreal length);
qreal pullBehind(qreal shift, qreal length);

struct Spring {
    qreal shift = 0;
    qreal speed = 0;

    void advance(qreal seconds);
    bool atRest() const { return shift == 0 && speed == 0; }
};

}

class OverscrollBounce : public QObject, public QQmlParserStatus {
    Q_OBJECT
    Q_INTERFACES(QQmlParserStatus)
    QML_ELEMENT

    Q_PROPERTY(QQuickItem *target READ target WRITE setTarget NOTIFY targetChanged REQUIRED FINAL)
    Q_PROPERTY(QPointF shift READ shift NOTIFY shiftChanged FINAL)

public:
    explicit OverscrollBounce(QObject *parent = nullptr);
    ~OverscrollBounce() override;

    QQuickItem *target() const { return m_target; }
    void setTarget(QQuickItem *target);
    QPointF shift() const { return {m_springs[0].shift, m_springs[1].shift}; }

    void classBegin() override {}
    void componentComplete() override;

signals:
    void targetChanged();
    void shiftChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    enum Axis { Across, Down };

    class Ticker : public QAbstractAnimation {
    public:
        explicit Ticker(std::function<void(qreal)> tick) : m_tick(std::move(tick)) {}
        int duration() const override { return -1; }
        void begin();
        void catchUp();

    protected:
        void updateCurrentTime(int milliseconds) override;

    private:
        std::function<void(qreal)> m_tick;
        QElapsedTimer m_sinceBegun;
        int m_last = -1;
    };

    void apply();
    bool scroll(const QWheelEvent *event);
    void forward(const QWheelEvent *event, Axis axis, qreal step);
    void letGo();
    void tick(qreal seconds);
    void show();

    qreal number(const char *name) const;
    qreal length(Axis axis) const;
    bool flicks(Axis axis) const;
    qreal roomFor(Axis axis, qreal step) const;

    QPointer<QQuickItem> m_target;
    QPointer<ContentShift> m_content;
    std::array<overscroll::Spring, 2> m_springs;
    std::array<bool, 2> m_held {};
    Ticker m_ticker;
    QPointF m_travelled;
    qreal m_speed = 0;
    quint64 m_lastTime = 0;
    bool m_complete = false;
    bool m_bounces = false;
    bool m_forwarding = false;
    bool m_carried = false;
};

}
