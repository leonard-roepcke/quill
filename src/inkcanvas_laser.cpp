#include "inkcanvas.h"

#include <algorithm>

void InkCanvas::laser_press_inplace(QPointF item_point)
{
    m_laser_timer.stop();
    m_laser = laser_pressed(std::move(m_laser), item_point + m_origin, m_zoom, m_clock.elapsed());
    update();
}

void InkCanvas::laser_release_inplace()
{
    m_laser = laser_lifted(std::move(m_laser), m_clock.elapsed());
    laser_tick_inplace();
}

void InkCanvas::laser_tick_inplace()
{
    update();
    const qint64 wait = laser_next_tick_ms(m_laser, m_clock.elapsed());
    if (wait >= 0)
        m_laser_timer.start(static_cast<int>(std::max<qint64>(wait, 1)));
}
