if (g::espSkeleton && canRenderRealSkeleton) {
    const ImU32 skeletonRenderCol = g::espVisibilityColoring && g::espSettings.presentation.visibilitySkeleton
        ? visibilityCol : skelCol;
    const float thickness = std::clamp(g::espSkeletonThickness, 0.5f, 4.0f);
    for (int segIdx = 0; segIdx < clippedSkeletonSegmentCount; ++segIdx) {
        const auto& seg = clippedSkeletonSegments[segIdx];
        drawList->AddLine(ImVec2(seg.first.x, seg.first.y), ImVec2(seg.second.x, seg.second.y), IM_COL32(0, 0, 0, 180), thickness + 1.4f);
        drawList->AddLine(ImVec2(seg.first.x, seg.first.y), ImVec2(seg.second.x, seg.second.y), skeletonRenderCol, thickness);
    }
    const auto drawClippedToeSegment = [&](int from, int to) {
        if (from < 0 || to < 0 || !boneClip[from].valid || !boneClip[to].valid)
            return;
        ScreenPos a{}, b{};
        if (!esp::render::ClipProjectedClipPoints(boneClip[from], boneClip[to], screenW, screenH, a, b))
            return;
        drawList->AddLine(ImVec2(a.x, a.y), ImVec2(b.x, b.y), IM_COL32(0, 0, 0, 180), thickness + 1.4f);
        drawList->AddLine(ImVec2(a.x, a.y), ImVec2(b.x, b.y), skeletonRenderCol, thickness);
    };
    if (hasLeftToeBone && leftToeBoneId >= 0)
        drawClippedToeSegment(esp::FOOT_HEEL_L, leftToeBoneId);
    if (hasRightToeBone && rightToeBoneId >= 0)
        drawClippedToeSegment(esp::FOOT_HEEL_R, rightToeBoneId);
    if (g::espSkeletonHeadCircle && boneWorldValid[esp::HEAD])
        esp::render::DrawHeadContour(*drawList, p, poseRenderOffset, boneWorld[esp::HEAD], nowUs,
            viewMatrix, screenW, screenH, g::espSkeletonHeadScale, thickness, skeletonRenderCol);
    if (g::espSkeletonDots) {
        for (int id : esp::kPlayerStoredBoneIds) {
            if (!boneWorldValid[id] || !boneScreen[id].onScreen) continue;
            const ImVec2 point(boneScreen[id].x, boneScreen[id].y);
            drawList->AddCircleFilled(point, 2.2f, IM_COL32(0, 0, 0, 180), 8);
            drawList->AddCircleFilled(point, 1.4f, skeletonRenderCol, 8);
        }
    }
}
