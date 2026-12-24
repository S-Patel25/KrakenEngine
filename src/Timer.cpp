#include "../include/Engine.h"

Timer::Timer() {
    QueryPerformanceFrequency(&m_frequency);
    QueryPerformanceCounter(&m_last);
}

void Timer::Tick() {
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    m_deltaTime = (float)(now.QuadPart - m_last.QuadPart) / (float)m_frequency.QuadPart;
    m_totalTime += m_deltaTime;
    m_last = now;

    // Clamp delta to avoid spiral of death on breakpoints / freezes
    if (m_deltaTime > 0.1f) m_deltaTime = 0.1f;
}
