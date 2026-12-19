/* Explicit clocks for game and UI animation. */
#include "nc_internal.h"

#include <limits.h>
#include <math.h>

float nc_ease(NcEase curve, float t)
{
    if (!(t > 0)) return 0;
    if (t >= 1) return 1;
    float u = 1 - t;
    switch (curve)
    {
    case NC_EASE_QUAD_IN: return t*t;
    case NC_EASE_QUAD_OUT: return 1 - u*u;
    case NC_EASE_QUAD_IN_OUT: return t < 0.5f ? 2*t*t : 1 - 2*u*u;
    case NC_EASE_CUBIC_IN: return t*t*t;
    case NC_EASE_CUBIC_OUT: return 1 - u*u*u;
    case NC_EASE_CUBIC_IN_OUT: return t < 0.5f ? 4*t*t*t : 1 - 4*u*u*u;
    case NC_EASE_SINE_IN_OUT: return 0.5f - 0.5f*cosf((float)NC_PI_INTERNAL*t);
    case NC_EASE_SMOOTHSTEP: return t*t*(3 - 2*t);
    case NC_EASE_BACK_OUT: return 1 + u*u*(1.70158f - 2.70158f*u);
    case NC_EASE_BOUNCE_OUT:
        t *= 2.75f;
        if (t < 1) return t*t;
        if (t < 2) return (t-1.5f)*(t-1.5f) + 0.75f;
        if (t < 2.5f) return (t-2.25f)*(t-2.25f) + 0.9375f;
        return (t-2.625f)*(t-2.625f) + 0.984375f;
    default: return t;
    }
}

NcTimer nc_make_timer(double seconds, bool repeat)
{
    if (!(seconds > 0) || !isfinite(seconds))
        return (NcTimer){ 0, 0, false, false, true };
    return (NcTimer){ seconds, 0, repeat, false, false };
}

void nc_restart_timer(NcTimer *timer)
{
    if (timer)
        *timer = nc_make_timer(timer->duration, timer->repeat);
}

int nc_update_timer(NcTimer *timer, double dt)
{
    if (!timer || timer->paused || timer->finished || !(dt > 0) || !isfinite(dt) ||
        !(timer->duration > 0) || !isfinite(timer->duration) ||
        !(timer->elapsed >= 0) || timer->elapsed >= timer->duration)
        return 0;

    double remaining = timer->duration - timer->elapsed;
    if (dt < remaining)
    {
        timer->elapsed += dt;
        if (timer->elapsed < timer->duration)
            return 0;
        dt = remaining;
    }
    if (!timer->repeat)
    {
        timer->elapsed = timer->duration;
        timer->finished = true;
        return 1;
    }

    dt -= remaining;
    timer->elapsed = fmod(dt, timer->duration);
    double extra = floor(dt / timer->duration);
    return extra >= INT_MAX - 1 ? INT_MAX : 1 + (int)extra;
}

NcTween nc_make_tween(float start, float end, double seconds, NcEase curve)
{
    NcTimer timer = nc_make_timer(seconds, false);
    return (NcTween){ timer, start, end, timer.finished ? end : start, curve };
}

float nc_update_tween(NcTween *tween, double dt)
{
    if (!tween)
        return 0;
    nc_update_timer(&tween->timer, dt);
    if (tween->timer.finished)
        tween->value = tween->end;
    else if (tween->timer.duration > 0)
    {
        float t = (float)(tween->timer.elapsed / tween->timer.duration);
        tween->value = nc_lerp(tween->start, tween->end, nc_ease(tween->curve, t));
    }
    return tween->value;
}

NcSequence nc_make_sequence(const NcSequenceStep *steps, int count, void *user)
{
    NcSequence sequence = { steps, count, 0, 0, user, false, false };
    if (!steps || count <= 0)
        sequence.finished = true;
    else
        for (int i = 0; i < count; i++)
            if (!isfinite(steps[i].duration) || steps[i].duration < 0)
            {
                sequence.finished = true;
                break;
            }
    return sequence;
}

void nc_restart_sequence(NcSequence *sequence)
{
    if (sequence)
        *sequence = nc_make_sequence(sequence->steps, sequence->count, sequence->user);
}

bool nc_update_sequence(NcSequence *s, double dt)
{
    if (!s || !s->steps || s->paused || s->finished || dt < 0 || !isfinite(dt) ||
        s->index < 0 || s->index >= s->count)
        return false;
    const NcSequenceStep *steps = s->steps;
    int count = s->count;
    while (s->index < count)
    {
        const NcSequenceStep *step = &steps[s->index];
        double remaining = step->duration - s->elapsed;
        if (dt < remaining)
        {
            s->elapsed += dt;
            if (step->value)
            {
                float t = (float)(s->elapsed / step->duration);
                *step->value = nc_lerp(step->start, step->end, nc_ease(step->curve, t));
            }
            return false;
        }
        dt -= remaining;
        if (step->value)
            *step->value = step->end;
        s->elapsed = 0;
        int next = ++s->index;
        s->finished = next == count;
        if (step->on_complete)
            step->on_complete(s->user);
        // Callbacks can restart, replace or pause the sequence.
        if (next == count)
            return true;
        if (s->paused || s->finished || s->index != next || s->steps != steps || s->count != count)
            return false;
    }
    return false;
}
