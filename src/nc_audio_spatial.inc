static bool nc__audio_vector(NcVec3 v)
{
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

bool nc_set_audio_listener(NcCamera3D camera, NcVec3 velocity)
{
    NcVec3 p = camera.position, up = camera.up;
    NcVec3 dir = nc_vec3_sub(camera.target, p);
    if (!nc_audio_ready || !nc__audio_vector(p) || !nc__audio_vector(velocity) ||
        !nc__audio_vector(dir) || !nc__audio_vector(up) ||
        !(nc_vec3_length(nc_vec3_cross(dir, up)) > 1e-6f))
        return false;
    dir = nc_vec3_normalize(dir);
    up = nc_vec3_normalize(up);
    ma_engine_listener_set_position(&nc_audio_engine, 0, p.x, p.y, p.z);
    ma_engine_listener_set_direction(&nc_audio_engine, 0, dir.x, dir.y, dir.z);
    ma_engine_listener_set_world_up(&nc_audio_engine, 0, up.x, up.y, up.z);
    ma_engine_listener_set_velocity(&nc_audio_engine, 0, velocity.x, velocity.y, velocity.z);
    return true;
}

bool nc_set_sound_3d(NcSound sound, const NcAudioSource *s)
{
    if (!nc__has_sound(sound))
        return false;
    if (s && (!nc__audio_vector(s->position) || !nc__audio_vector(s->velocity) ||
              !(s->min_distance > 0 && s->max_distance > s->min_distance) ||
              !isfinite(s->max_distance) || !isfinite(s->rolloff) || s->rolloff < 0 ||
              !isfinite(s->doppler) || s->doppler < 0))
        return false;
    for (int i = 0; i < sound.data->initialized; ++i)
    {
        ma_sound *voice = &sound.data->voices[i];
        if (s)
        {
            NcVec3 p = s->position, v = s->velocity;
            ma_sound_set_position(voice, p.x, p.y, p.z);
            ma_sound_set_velocity(voice, v.x, v.y, v.z);
            ma_sound_set_attenuation_model(voice, ma_attenuation_model_inverse);
            ma_sound_set_min_distance(voice, s->min_distance);
            ma_sound_set_max_distance(voice, s->max_distance);
            ma_sound_set_rolloff(voice, s->rolloff);
            ma_sound_set_doppler_factor(voice, s->doppler);
        }
        ma_sound_set_spatialization_enabled(voice, s != NULL);
    }
    return true;
}
