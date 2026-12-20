// Stereo delay lines. 'filled' makes disabling an effect discard its tail
// without clearing a second of samples on the real-time thread.
typedef struct NcDelayLine {
    float *pcm;
    unsigned size, head, filled;
} NcDelayLine;

typedef struct NcBusFx {
    NcDelayLine pitch, echo, room[4];
    double phase;
} NcBusFx;

static bool nc__line_init(NcDelayLine *line, unsigned size)
{
    line->size = size;
    line->pcm = calloc(size, 2 * sizeof(float));
    return line->pcm != NULL;
}

static bool nc__fx_init(NcBusFx *fx, unsigned rate)
{
    static const double lengths[] = {0.0297, 0.0371, 0.0411, 0.0437};
    for (int i = 0; i < 4; ++i)
        if (!nc__line_init(&fx->room[i], (unsigned)(rate * lengths[i]) + 1))
            return false;
    return nc__line_init(&fx->pitch, rate / 20 + 3) && nc__line_init(&fx->echo, rate);
}

static void nc__fx_free(NcBusFx *fx)
{
    free(fx->pitch.pcm);
    free(fx->echo.pcm);
    for (int i = 0; i < 4; ++i)
        free(fx->room[i].pcm);
}

static float nc__tap(const NcDelayLine *line, unsigned age, unsigned ch)
{
    if (age > line->filled)
        return 0;
    unsigned pos = line->head + line->size - age;
    if (pos >= line->size)
        pos -= line->size;
    return line->pcm[pos * 2 + ch];
}

static void nc__advance_line(NcDelayLine *line)
{
    if (++line->head == line->size)
        line->head = 0;
    if (line->filled < line->size)
        ++line->filled;
}

static float nc__grain(const NcDelayLine *line, double phase, unsigned ch)
{
    double age = 1 + phase * (line->size - 3);
    unsigned n = (unsigned)age;
    float a = nc__tap(line, n, ch), b = nc__tap(line, n + 1, ch);
    return a + (b - a) * (float)(age - n);
}

static void nc__apply_fx(NcBusFx *fx, const NcBusSettings *s, float *out, unsigned count)
{
    unsigned delay = (unsigned)round(s->delay_seconds * fx->echo.size);
    if (!delay || !s->delay_mix)
        fx->echo.filled = delay = 0;
    if (!s->reverb)
        for (int i = 0; i < 4; ++i)
            fx->room[i].filled = 0;
    if (!s->pitch_semitones)
        fx->pitch.filled = 0;
    if (!delay && !s->reverb && !s->pitch_semitones && !s->distortion)
        return;

    double step = (1 - exp2(s->pitch_semitones / 12.0)) / (fx->pitch.size - 3);
    float drive = 20 * s->distortion;
    for (unsigned frame = 0; frame < count; ++frame, out += 2)
    {
        // Two moving read heads half a window apart. Crossfade at the
        // wraps so pitch can change without consuming extra input frames.
        if (s->pitch_semitones)
        {
            NcDelayLine *p = &fx->pitch;
            double a = fx->phase, b = a < 0.5 ? a + 0.5 : a - 0.5;
            float w = (float)(1 - fabs(2 * a - 1));
            for (unsigned ch = 0; ch < 2; ++ch)
            {
                p->pcm[2 * p->head + ch] = out[ch];
                out[ch] = w * nc__grain(p, a, ch) + (1 - w) * nc__grain(p, b, ch);
            }
            nc__advance_line(p);
            fx->phase += step;
            fx->phase -= floor(fx->phase);
        }
        if (drive)
            for (unsigned ch = 0; ch < 2; ++ch)
                out[ch] *= (1 + drive) / (1 + drive * fabsf(out[ch]));
        if (delay)
        {
            NcDelayLine *e = &fx->echo;
            for (unsigned ch = 0; ch < 2; ++ch)
            {
                float wet = nc__tap(e, delay, ch);
                e->pcm[2 * e->head + ch] = out[ch] + wet * s->delay_feedback;
                out[ch] += (wet - out[ch]) * s->delay_mix;
            }
            nc__advance_line(e);
        }
        if (s->reverb)
        {
            // Four parallel feedback combs with staggered reflection times.
            float wet[2] = {0};
            for (int i = 0; i < 4; ++i)
            {
                NcDelayLine *r = &fx->room[i];
                for (unsigned ch = 0; ch < 2; ++ch)
                {
                    float tap = nc__tap(r, r->size, ch);
                    r->pcm[r->head * 2 + ch] = out[ch] + tap * (0.79f - 0.03f * i);
                    wet[ch] += tap * 0.25f;
                }
                nc__advance_line(r);
            }
            for (unsigned ch = 0; ch < 2; ++ch)
                out[ch] += (wet[ch] - out[ch]) * s->reverb;
        }
    }
}
