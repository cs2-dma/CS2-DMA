        int newEntityCount = 0;
        int dynamicRefreshCount = 0;
        if (worldScanOk) {
            
            
            
            
            for (int candidateIdx = 0; candidateIdx < worldCandidateCount; ++candidateIdx) {
                const int idx = s_worldCandidateIndices[candidateIdx];
                const int blockIdx = idx >> 9;
                const bool blockReadComplete =
                    blockIdx >= 0 &&
                    blockIdx < blockCount &&
                    esp::data::IsWorldFieldReadComplete(
                        worldBlockReadBytes[blockIdx],
                        sizeof(uintptr_t));
                const bool entityReadComplete =
                    blockReadComplete &&
                    app::memory_address::IsCompleteGamePointerSample(
                        worldEntities[idx], worldEntityReadBytes[idx]);
                worldEntityReadComplete[idx] = entityReadComplete ? 1u : 0u;
                if (!entityReadComplete) {
                    if (worldDomainBombRescueDue &&
                        s_worldEntityItemIds[idx] == kWeaponC4Id)
                        worldScanC4ReadIncomplete = true;
                    worldEntities[idx] = s_worldEntityRefs[idx];
                    continue;
                }
                const uintptr_t ent = worldEntities[idx];
                if (!ent)
                    continue;

                const bool entityUnchanged = (ent == s_worldEntityRefs[idx]);
                const auto cachedNodeClass = static_cast<esp::data::WorldEntityClass>(s_worldEntityClassKinds[idx]);
                const bool acceptsNullNode = cachedNodeClass == esp::data::WorldEntityClass::Inferno ||
                    cachedNodeClass == esp::data::WorldEntityClass::SmokeProjectile;
                if (entityUnchanged && (s_cachedWorldSceneNodes[idx] || acceptsNullNode)) {
                    const bool cachedC4 =
                        s_worldEntityItemIds[idx] == kWeaponC4Id &&
                        worldDomainBombRescueDue;
                    bool sceneNodeComplete = true;
                    if (worldSceneNodeRefreshRequested[idx] != 0u) {
                        sceneNodeComplete =
                            app::memory_address::IsCompleteGamePointerSample(
                                worldSceneNodes[idx], worldSceneNodeReadBytes[idx]) &&
                            (worldSceneNodes[idx] != 0 || acceptsNullNode);
                        if (!sceneNodeComplete) {
                            if (cachedC4)
                                worldScanC4ReadIncomplete = true;
                            worldSceneNodes[idx] = s_cachedWorldSceneNodes[idx];
                        } else if (worldSceneNodes[idx] != s_cachedWorldSceneNodes[idx]) {
                            worldSceneNodeChanged[idx] = 1u;
                            ++dynamicRefreshCount;
                        }
                    } else {
                        worldSceneNodes[idx] = s_cachedWorldSceneNodes[idx];
                    }
                    const bool ownerRefreshRequested =
                        needsWorldOwnerRefreshForItemId(s_worldEntityItemIds[idx]) &&
                        ofs.C_BaseEntity_m_hOwnerEntity > 0;
                    const bool ownerComplete =
                        !ownerRefreshRequested ||
                        esp::data::IsWorldFieldReadComplete(
                            worldOwnerReadBytes[idx],
                            sizeof(uint32_t));
                    if (!ownerComplete) {
                        if (cachedC4)
                            worldScanC4ReadIncomplete = true;
                        worldOwnerHandles[idx] = s_cachedWorldOwnerHandles[idx];
                    }
                    const bool refreshedSubclass =
                        s_identityRefreshMask[idx] != 0u &&
                        esp::data::IsWorldFieldReadComplete(
                            worldSubclassReadBytes[idx],
                            sizeof(uint32_t));
                    const bool refreshedItemDefinition =
                        s_identityRefreshMask[idx] != 0u &&
                        esp::data::IsWorldFieldReadComplete(
                            worldItemDefReadBytes[idx],
                            sizeof(uint16_t));
                    if (!refreshedSubclass)
                        worldSubclassIds[idx] = s_worldEntitySubclassIds[idx];
                    if (!refreshedItemDefinition)
                        worldItemDefs[idx] = s_worldEntityItemIds[idx];
                    worldClassKinds[idx] = s_worldEntityClassKinds[idx];
                    worldBasicDetailsComplete[idx] =
                        esp::data::AreWorldBasicDetailsComplete(
                            sceneNodeComplete,
                            true)
                            ? 1u
                            : 0u;
                } else {
                    constexpr int kMaxWorldNewEntityProbesPerScan = 48;
                    if (newEntityCount >= kMaxWorldNewEntityProbesPerScan) {
                        worldEntityReadComplete[idx] = 0u;
                        worldBasicDetailsComplete[idx] = 0u;
                        continue;
                    }
                    ++newEntityCount;
                    // Cached dependent reads were queued for the previous entity.
                    // Reset values AND completion counts before reading a replacement,
                    // or an incomplete new read can inherit the old entity's success.
                    const DWORD entityBytes = worldEntityReadBytes[idx];
                    resetWorldScratchSlot(idx);
                    worldEntities[idx] = ent;
                    worldEntityReadBytes[idx] = entityBytes;
                    worldEntityReadComplete[idx] = 1u;
                    worldDetailsReadQueued[idx] = 1u;
                    if (entityUnchanged)
                        worldClassKinds[idx] = s_worldEntityClassKinds[idx];
                    s_positionReadAttemptedMask[idx] = 0;
                    s_identityRefreshMask[idx] = 0;



                    mem.AddScatterReadRequest(
                        handle,
                        ent + ofs.C_BaseEntity_m_pGameSceneNode,
                        &worldSceneNodes[idx],
                        sizeof(uintptr_t),
                        &worldSceneNodeReadBytes[idx]);
                    if (wantsWorldOwnerHandles && ofs.C_BaseEntity_m_hOwnerEntity > 0) {
                        mem.AddScatterReadRequest(
                            handle,
                            ent + ofs.C_BaseEntity_m_hOwnerEntity,
                            &worldOwnerHandles[idx],
                            sizeof(uint32_t),
                            &worldOwnerReadBytes[idx]);
                    }
                    if (!bombOnlyWorldMode && ofs.C_BaseEntity_m_nSubclassID > 0) {
                        mem.AddScatterReadRequest(
                            handle,
                            ent + ofs.C_BaseEntity_m_nSubclassID,
                            &worldSubclassIds[idx],
                            sizeof(uint32_t),
                            &worldSubclassReadBytes[idx]);
                    }
                    if (wantsWorldIdentityData && ofs.CEntityInstance_m_pEntity > 0) {
                        mem.AddScatterReadRequest(
                            handle,
                            ent + ofs.CEntityInstance_m_pEntity,
                            &worldIdentities[idx],
                            sizeof(uintptr_t),
                            &worldIdentityReadBytes[idx]);
                    }
                    // Item definition is the independent numeric identity path.
                    // Keep it for utility scans: designerName requires three DMA
                    // hops and can transiently fail when a new entity is created.
                    const bool wantsItemDefinition =
                        esp::data::ShouldReadWorldItemDefinition(
                            wantsWorldUtilityData,
                            worldDomainDroppedItemsDue,
                            worldDomainBombRescueDue);
                    if (wantsItemDefinition &&
                        ofs.C_EconEntity_m_AttributeManager > 0 &&
                        ofs.C_AttributeContainer_m_Item > 0 &&
                        ofs.C_EconItemView_m_iItemDefinitionIndex > 0) {
                        const uintptr_t itemDefAddress =
                            ent + ofs.C_EconEntity_m_AttributeManager + ofs.C_AttributeContainer_m_Item + ofs.C_EconItemView_m_iItemDefinitionIndex;
                        mem.AddScatterReadRequest(
                            handle,
                            itemDefAddress,
                            &worldItemDefs[idx],
                            sizeof(uint16_t),
                            &worldItemDefReadBytes[idx]);
                    }
                }
            }
            
            if (newEntityCount > 0 || cachedIdentityRefreshCount > 0) {
                if (newEntityCount > 0)
                    executeOptionalScatterRead();
                for (int candidateIdx = 0; candidateIdx < worldCandidateCount; ++candidateIdx) {
                    const int idx = s_worldCandidateIndices[candidateIdx];
                    if (!worldEntityReadComplete[idx] ||
                        !worldEntities[idx] ||
                        worldDetailsReadQueued[idx] == 0u) {
                        continue;
                    }
                    const bool sceneNodeComplete =
                        esp::data::IsWorldFieldReadComplete(
                            worldSceneNodeReadBytes[idx],
                            sizeof(uintptr_t)) &&
                        isLikelyGamePointer(worldSceneNodes[idx]);
                    const bool subclassComplete =
                        bombOnlyWorldMode ||
                        ofs.C_BaseEntity_m_nSubclassID <= 0 ||
                        esp::data::IsWorldFieldReadComplete(
                            worldSubclassReadBytes[idx],
                            sizeof(uint32_t));
                    const bool itemDefComplete =
                        esp::data::IsWorldFieldReadComplete(
                            worldItemDefReadBytes[idx],
                            sizeof(uint16_t));
                    const bool sameEntity = worldEntities[idx] == s_worldEntityRefs[idx];
                    if (!subclassComplete && sameEntity)
                        worldSubclassIds[idx] = s_worldEntitySubclassIds[idx];
                    if (!itemDefComplete)
                        worldItemDefs[idx] = sameEntity ? s_worldEntityItemIds[idx] : 0u;
                    if (!esp::data::IsWorldFieldReadComplete(
                            worldOwnerReadBytes[idx],
                            sizeof(uint32_t))) {
                        worldOwnerHandles[idx] = 0;
                    }
                    worldBasicDetailsComplete[idx] =
                        esp::data::AreWorldBasicDetailsComplete(
                            sceneNodeComplete,
                            subclassComplete)
                            ? 1u
                            : 0u;
                    if (worldBasicDetailsComplete[idx])
                        ++dynamicRefreshCount;
                }

                int identityCount = 0;
                const auto designerNameOffset = ofs.CEntityIdentity_m_designerName;
                if (wantsWorldIdentityData && designerNameOffset > 0) {
                    for (int candidateIdx = 0; candidateIdx < worldCandidateCount; ++candidateIdx) {
                        const int idx = s_worldCandidateIndices[candidateIdx];
                        if (!worldEntityReadComplete[idx] || !worldEntities[idx]) {
                            continue;
                        }
                        const bool entityChanged =
                            worldEntities[idx] != s_worldEntityRefs[idx];
                        if (!entityChanged && worldDetailsReadQueued[idx] == 0u &&
                            s_identityRefreshMask[idx] == 0u) {
                            continue;
                        }
                        if (esp::data::IsWorldDesignerNamePointerSample(
                                worldDesignerNamePtrs[idx], worldDesignerNamePtrReadBytes[idx])) {
                            continue;
                        }
                        const bool hasInstanceIdentity = esp::data::IsWorldDesignerNamePointerSample(
                            worldIdentities[idx], worldIdentityReadBytes[idx]);
                        uintptr_t identity = worldIdentities[idx];
                        if (!hasInstanceIdentity) {
                            const int block = idx >> 9;
                            if (block >= blockCount || !isLikelyGamePointer(worldBlocks[block]) ||
                                designerNameOffset >= s_activeEntitySlotSize ||
                                s_activeEntitySlotSize - designerNameOffset < sizeof(uintptr_t))
                                continue;
                            identity = worldBlocks[block] + s_activeEntitySlotSize * (idx & kEntitySlotMask);
                        }
                        mem.AddScatterReadRequest(
                            handle,
                            identity + designerNameOffset,
                            &worldDesignerNamePtrs[idx],
                            sizeof(uintptr_t),
                            &worldDesignerNamePtrReadBytes[idx]);
                        ++identityCount;
                    }
                }
                if (identityCount > 0)
                    executeOptionalScatterRead();

#if defined(VMMDLL_FLAG_NOCACHE)
                // Interned Source 2 designer-name pointers are immutable within a scene/session.
                // Cache resolved strings locally to eliminate repeated DMA hops on entity spawns.
                struct DesignerNameCacheEntry {
                    uintptr_t ptr = 0;
                    DWORD bytes = 0;
                    char name[64] = {};
                };
                static thread_local std::array<DesignerNameCacheEntry, 256> s_designerNameCache{};
                static thread_local uint64_t s_designerNameCacheScene = 0;
                static thread_local uint64_t s_designerNameCacheSession = 0;
                const uint64_t currentDesignerScene = s_sceneResetSerial.load(std::memory_order_relaxed);
                const uint64_t currentDesignerSession = s_dmaSessionGeneration.load(std::memory_order_relaxed);
                if (s_designerNameCacheScene != currentDesignerScene ||
                    s_designerNameCacheSession != currentDesignerSession) {
                    s_designerNameCacheScene = currentDesignerScene;
                    s_designerNameCacheSession = currentDesignerSession;
                    s_designerNameCache = {};
                }
                auto designerCacheSlot = [](uintptr_t ptr) noexcept -> size_t {
                    return ((ptr >> 4u) ^ (ptr >> 13u)) & 255u;
                };

                int designerNameCount = 0;
                VMMDLL_SCATTER_HANDLE nameHandle = handle;
                if (!s_cachedMetadataScatterHandle)
                    s_cachedMetadataScatterHandle = CreateTrackedScatterHandle(mem, true);
                if (s_cachedMetadataScatterHandle)
                    nameHandle = s_cachedMetadataScatterHandle;

                for (int candidateIdx = 0; candidateIdx < worldCandidateCount; ++candidateIdx) {
                    const int idx = s_worldCandidateIndices[candidateIdx];
                    if (!esp::data::IsWorldDesignerNamePointerSample(
                            worldDesignerNamePtrs[idx], worldDesignerNamePtrReadBytes[idx])) {
                        continue;
                    }
                    if (worldDesignerNameReadBytes[idx] != 0u) {
                        continue;
                    }
                    const auto& cached = s_designerNameCache[designerCacheSlot(worldDesignerNamePtrs[idx])];
                    if (cached.ptr == worldDesignerNamePtrs[idx] && cached.bytes > 0u) {
                        const size_t copyLen = (std::min)(static_cast<size_t>(cached.bytes), sizeof(worldDesignerNames[idx]) - 1u);
                        std::memcpy(worldDesignerNames[idx], cached.name, copyLen);
                        worldDesignerNames[idx][copyLen] = '\0';
                        worldDesignerNameReadBytes[idx] = static_cast<DWORD>(copyLen);
                        continue;
                    }
                    mem.AddScatterReadRequest(
                        nameHandle,
                        worldDesignerNamePtrs[idx],
                        worldDesignerNames[idx],
                        sizeof(worldDesignerNames[idx]) - 1u,
                        &worldDesignerNameReadBytes[idx]);
                    ++designerNameCount;
                }
                if (designerNameCount > 0) {
                    if (!timedService(nameHandle) && nameHandle == s_cachedMetadataScatterHandle) {
                        CloseTrackedScatterHandle(mem, s_cachedMetadataScatterHandle);
                        s_cachedMetadataScatterHandle = nullptr;
                    }
                    for (int candidateIdx = 0; candidateIdx < worldCandidateCount; ++candidateIdx) {
                        const int idx = s_worldCandidateIndices[candidateIdx];
                        if (!esp::data::IsWorldDesignerNamePointerSample(
                                worldDesignerNamePtrs[idx], worldDesignerNamePtrReadBytes[idx])) {
                            continue;
                        }
                        if (worldDesignerNameReadBytes[idx] == 0u)
                            continue;
                        const auto resolvedName = esp::data::ReadWorldDesignerName(
                            worldDesignerNames[idx], sizeof(worldDesignerNames[idx]),
                            worldDesignerNameReadBytes[idx]);
                        if (resolvedName.empty())
                            continue;
                        auto& entry = s_designerNameCache[designerCacheSlot(worldDesignerNamePtrs[idx])];
                        entry.ptr = worldDesignerNamePtrs[idx];
                        const size_t storeLen = (std::min)(
                            static_cast<size_t>(worldDesignerNameReadBytes[idx]),
                            sizeof(entry.name) - 1u);
                        std::memcpy(entry.name, worldDesignerNames[idx], storeLen);
                        entry.name[storeLen] = '\0';
                        entry.bytes = static_cast<DWORD>(storeLen);
                    }
                }
#else
                int designerNameCount = 0;
                for (int candidateIdx = 0; candidateIdx < worldCandidateCount; ++candidateIdx) {
                    const int idx = s_worldCandidateIndices[candidateIdx];
                    if (!esp::data::IsWorldDesignerNamePointerSample(
                            worldDesignerNamePtrs[idx], worldDesignerNamePtrReadBytes[idx])) {
                        continue;
                    }
                    if (worldDesignerNameReadBytes[idx] != 0u) {
                        continue;
                    }
                    mem.AddScatterReadRequest(
                        handle,
                        worldDesignerNamePtrs[idx],
                        worldDesignerNames[idx],
                        sizeof(worldDesignerNames[idx]) - 1u,
                        &worldDesignerNameReadBytes[idx]);
                    ++designerNameCount;
                }
                if (designerNameCount > 0)
                    executeOptionalScatterRead();
#endif

                for (int candidateIdx = 0; candidateIdx < worldCandidateCount; ++candidateIdx) {
                    const int idx = s_worldCandidateIndices[candidateIdx];
                    const auto designerName = esp::data::ReadWorldDesignerName(
                        worldDesignerNames[idx], sizeof(worldDesignerNames[idx]),
                        worldDesignerNameReadBytes[idx]);
                    if (designerName.empty()) {
                        continue;
                    }
                    const auto entityClass = esp::data::ClassifyWorldDesignerName(
                        designerName);
                    if (!esp::data::IsWorldDesignerNamePointerSample(worldIdentities[idx], worldIdentityReadBytes[idx]) &&
                        entityClass != esp::data::WorldEntityClass::Inferno &&
                        entityClass != esp::data::WorldEntityClass::PlantedC4)
                        continue;
                    if (entityClass == esp::data::WorldEntityClass::Unknown &&
                        worldEntities[idx] == s_worldEntityRefs[idx] &&
                        worldClassKinds[idx] == static_cast<uint8_t>(esp::data::WorldEntityClass::Inferno) &&
                        esp::data::IsUnspecifiedFireDesignerName(designerName))
                        continue;
                    worldClassKinds[idx] = static_cast<uint8_t>(entityClass);
                    if (entityClass == esp::data::WorldEntityClass::Inferno &&
                        worldSceneNodes[idx] == 0 && worldSceneNodeReadBytes[idx] == sizeof(uintptr_t))
                        worldBasicDetailsComplete[idx] = 1u;
                    rememberEntityClass(worldSubclassIds[idx], entityClass);
                    const uint16_t inferredItemId = esp::weapons::WeaponItemIdFromDesignerName(designerName);
                    worldItemDefs[idx] = esp::data::CanonicalWorldItemId(worldItemDefs[idx], entityClass, inferredItemId);
                }
            }
        }
