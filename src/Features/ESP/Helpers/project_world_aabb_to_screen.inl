static bool ProjectWorldAabbToScreen(const Vector3& origin,
                                     const Vector3& mins,
                                     const Vector3& maxs,
                                     const view_matrix_t& matrix,
                                     float screenW,
                                     float screenH,
                                     ImVec2* outMin,
                                     ImVec2* outMax)
{
    ScreenPos lower{}, upper{};
    if (!esp::render::ProjectWorldBounds(origin, mins, maxs, matrix,
            screenW, screenH, lower, upper))
        return false;
    if (outMin)
        *outMin = ImVec2(lower.x, lower.y);
    if (outMax)
        *outMax = ImVec2(upper.x, upper.y);
    return true;
}
