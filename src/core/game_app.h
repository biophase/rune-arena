#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <deque>
#include <future>
#include <random>

#include <raylib.h>

#include "render/map_water.h"
#include "render/static_shadows.h"
#include "render/tall_grass.h"
#include "render/sprite_teleport.h"
#include "ui/health_damage_bar.h"
#include "ui/menu_background.h"
#include "ui/menu_logo.h"
#include "ui/ui_main_menu.h"
#include "core/playtest_log.h"
#include "ai/bot_director.h"
#include "assets/map_loader.h"
#include "assets/composite_effects_loader.h"
#include "assets/modular_character_asset.h"
#include "assets/objects_database.h"
#include "assets/sprite_metadata.h"
#include "config/config_manager.h"
#include "config/controls_manager.h"
#include "emitters/smoke_emitter.h"
#include "events/event_queue.h"
#include "game/game_state.h"
#include "gameplay/equipment_registry.h"
#include "gameplay/hit_shape_library.h"
#include "gameplay/loot_tables.h"
#include "gameplay/spell_runtime_registry.h"
#include "modes/castle_charge_mode.h"
#include "modes/most_kills_mode.h"
#include "net/discovery_service.h"
#include "net/network_manager.h"
#include "spells/spell_pattern_loader.h"

struct ActionIntent;

enum class AppScreen {
    MainMenu,
    Connecting,
    Lobby,
    LoadingMatchMap,
    InMatch,
    PostMatch,
};

struct InfluenceDistanceField {
    int width = 0;
    int height = 0;
    std::vector<Color> pixels;
};

struct InfluenceBuildRequest {
    uint64_t signature = 0;
    int generation = 0;
    int map_width = 0;
    int map_height = 0;
    int cell_size = 0;
    int samples_per_tile = 1;
    std::vector<InfluenceZoneCell> zones;
};

struct InfluenceBuildResult {
    uint64_t signature = 0;
    int generation = 0;
    InfluenceDistanceField red_field;
    InfluenceDistanceField blue_field;
};

class GameApp {
  public:
    explicit GameApp(bool force_windowed_launch = false, bool headless = false);

    bool Initialize(const std::string& bot_profiles_path = {});
    void Run(void (*pump_platform_callbacks)() = nullptr);
    void Shutdown();

  private:
    friend class ai::BotDirector;
    friend class HeadlessRunner;
    friend class WaterMapPreview;
    friend struct BotScenarioTests;
    friend struct TideHookTests;
    friend struct ManaCrystalTests;
    friend struct BreachTests;
    friend struct RollingBandTests;
    friend struct StaffWaveTests;
    friend struct CastleSkillTests;
    friend struct TallGrassTests;
    friend struct NetworkLab;
    bool headless_ = false;
    bool IsSimulationHost() const { return headless_ || network_manager_.IsHost(); }
    void InitializeHeadlessAssets();
    bool BeginHostSimulation(uint32_t seed);
    void ReadHumanInputs();
    void RefreshHostRoster();
    void PublishLobby();
    void RenderBotSetup();
    std::vector<ai::Profile> bot_profiles_;
    std::vector<ai::BotSlot> bot_slots_;
    bool fill_empty_seats_ = false;
    bool guest_auto_fill_ = false;
    int MaxLobbyBots() const;
    ai::BotDirector bot_director_;
    bool bot_setup_open_ = false;

    struct ActiveModularAttackVisual;

    void Update(float dt);
    void Render();
    void CaptureFrameInputEdges();

    void UpdateMainMenu(float dt);
    void UpdateConnecting(float dt);
    void UpdateLobby(float dt);
    void UpdateLoadingMatchMap(float dt);
    void UpdateMatch(float dt);
    void BeginPostMatch();
    void UpdatePostMatch(float dt);
    void UpdateClientVisualSmoothing(float dt);
    void ApplyClientLocalInputPreview(const ClientInputMessage& input, float dt);
    void PumpInfluenceFieldBuilds();
    void StartPendingInfluenceFieldBuild();
    void ApplyInfluenceBuildResult(InfluenceBuildResult&& result);

    void StartAsHost();
    void StartAsClient(const DiscoveredHost& host);
    void BrowseRooms();
    void HandleMainMenu(const MainMenuUiResult& action);
    void MenuError(std::string message);
    DiscoveredHost RoomListing() const;
    void ReturnToLobby();
    void ClearRoundState();
    void ReturnToMainMenu();
    void RefreshLobbyMapCatalog();
    void SetSelectedLobbyMapIndex(int index);
    std::string BuildLobbyMapOptionsText() const;
    std::string GetSelectedLobbyMapLabel() const;
    bool RebuildLobbyMapPreview();
    void ClearLobbyMapPreviewTexture();
    void ApplyLobbyPreviewTextureFromPngBytes(const std::vector<uint8_t>& png_bytes);
    void MapTransferFailed(const char* reason);
    void PumpMapTransferMessages();
    void BeginClientMatchMapLoading(const MatchStartMessage& message);
    bool FinalizeClientTransferredMap();
    bool SendSelectedMapToClients(int transfer_id, const std::vector<uint8_t>& file_bytes);
    bool LoadMapOrFallback(const std::string& preferred_map_path);

    void StartMatchAsHost();
    void ApplySnapshotToClientState(const ServerSnapshotMessage& snapshot);
    void BroadcastHostSnapshot();
    void ClearInfluenceZoneVisuals();
    void DrainIncomingConsoleMessages();
    void UpdateConsoleMessages(float dt);
    void AddConsoleMessage(const ConsoleMessage& message);
    void BroadcastConsoleMessageToAll(const ConsoleMessage& message);
    void SendConsoleMessageToPlayer(int player_id, const ConsoleMessage& message);
    void SendConsoleMessageToTeam(int team, const ConsoleMessage& message);
    void ConsumeRemoteSpellVisualEvents();
    void PlayArcanePuff(GridCoord cell, float age = 0.0f);
    void PlayArcanePuffAt(Vector2 position, float age, bool sound);
    bool TryHandleCheatCommand(const ChatSubmitMessage& message, const Player& sender);
    std::string ResolveSpawnCheatPrototypeId(const std::string& item_name) const;
    void SendCheatCommandFeedback(int player_id, const std::string& text, Color color);
    void HandleHostChatSubmit(const ChatSubmitMessage& message);
    void HandleDisconnectedRemotePlayers();
    void MaybeBroadcastMatchEndCountdown();
    void RecordKillTimelinePoint();
    bool TryOpenChatInput();
    void UpdateChatInput();
    void CancelChatInput();
    void SubmitChatInput(bool team_only);
    bool TryBuildPrivateChatSubmit(const std::string& text, ChatSubmitMessage* out_message) const;

    ClientInputMessage BuildLocalInput(int local_player_id);
    void SimulateHostGameplay(float dt);
    void SimulatePlayerFromInput(Player& player, const ClientInputMessage& input, float dt);
    void UpdateArena(float dt);
    void UpdateRespawns(float dt);
    void UpdateDamagePopups(float dt);
    void UpdateMapObjects(float dt);
    void FinishMapObjectSpawn(MapObjectInstance& object);
    void UpdateIceWalls(float dt);
    void UpdateRunes(float dt);
    void UpdateCastles(float dt);
    void UpdateFireSpirits(float dt);
    bool CastFireExplosion(const SpellRuntimeMatch& match);
    void QueueFireExplosion(const FireWaveStartMessage& wave, double arrival);
    void ReceiveFireWave(const FireWaveStartMessage& wave, float simulation_time);
    void UpdateFireExplosions();
    void UpdateFireWaveSegments(float dt);
    void UpdateEmbersTileModifiers(float dt);
    void UpdatePlayerStatusEffects(Player& player, float dt);
    bool CastHealingField(const SpellRuntimeMatch& match);
    bool CastBreach(const SpellRuntimeMatch& match);
    bool CastRollingBand(const SpellRuntimeMatch& match);
    void ClipRollingBand(RollingBand& band, bool check_scenery) const;
    void UpdateRollingBands();
    Vector2 RollingBandBoost(const Player& player, Vector2 movement, float now) const;
    void AdvancePlayerWalk(Player& player, Vector2 movement, bool pulled, float dt, float now);
    void UpdateBreaches(float dt);
    void AdvanceBreach(BreachDrill& drill, float previous_age);
    bool DrillTarget(BreachDrill& drill);
    void DamageIceWall(IceWallPiece& wall, int damage);
    bool CastManaCrystal(const SpellRuntimeMatch& match);
    void UpdateManaCrystalAuras();
    void RenderManaCrystalAura(const MapObjectInstance& object);
    void UpdateHealingFields();
    void RenderHealingPillar(const HealingField& field, std::size_t index, float age);
    bool CastHotEarthSpray(const SpellRuntimeMatch& match);
    void EmitEarthShot(const MapObjectInstance& earth, Vector2 velocity);
    enum class EarthShotEvent { Launch, Impact };
    void PlayEarthShotEffect(EarthShotEvent event, Vector2 position, Vector2 travel_velocity);
    void UpdateHotEarthSprays(float dt);
    void DrawHotEarthGlows(Rectangle view) const;
    void UpdateProjectiles(float dt);
    void UpdateProjectileTrails(float dt);
    void FinishFireBoltTrail(Projectile& projectile);
    void UpdateExplosions(float dt);
    void UpdateLightningEffects(float dt);
    void UpdateGrapplingHooks(float dt);
    void AdvanceGrapplingHead(GrapplingHook& hook, const Player& owner, float dt);
    bool AdvanceGrapplingPull(GrapplingHook& hook, Player& mover, const Player& owner, float dt);
    void UpdateCompositeEffects(float dt);
    void UpdateFireStormCasts(float dt);
    void UpdateFireStormDummies(float dt);
    void UpdateEarthRootsGroups(float dt);
    void ResolvePlayerCollisions();
    void ResolvePlayerVsMapObjects(Player& player);
    void ResolvePlayerVsIceWalls(Player& player);
    void ResolvePlayerVsIceWallsLocal(Player& player);
    void PushPlayersOutOfIceWall(const GridCoord& cell);
    void AdvanceKnockback(Player& player);
    void HandleMeleeHit(Player& attacker);
    const Rune* SelectStaffRune(const HitShapeDefinition& shape, Vector2 pivot, float rotation) const;
    void TryActivateStaffWave(Player& caster, const HitShapeDefinition& shape, Vector2 pivot, float rotation);
    void UpdateStaffOrbs(float dt);
    void AdvanceStaffOrb(StaffOrb& orb, float previous_age);
    void TryStaffBlink(StaffOrb& orb);
    bool StaffLandingClear(Vector2 position, int caster_id) const;
    void PlayStaffImpact(const StaffOrb& orb);
    void HandleEventsHost();
    void UpdateProjectileEmitters();
    void UpdateSnowParticleEmitters(float dt);
    void UpdateFireStormArcVisuals(float dt);
    void UpdateParticles(float dt);
    void UpdateHammerImpactEffects(float dt);
    void SpawnDamageHitParticles(Vector2 target_pos, std::optional<Vector2> damage_world_pos);
    void SpawnHammerImpactEffect(Vector2 world_pos, bool heavy);
    void SpawnProjectileExplosion(const Projectile& projectile, std::optional<int> excluded_target_id);
    void SpawnLightningEffect(Vector2 start, Vector2 end, float idle_duration_seconds, bool volatile_variant = false,
                              const char* born_animation_key = nullptr, const char* idle_animation_key = nullptr,
                              const char* death_animation_key = nullptr);
    void UpdatePrimaryAttack(Player& player, const ActionIntent& intent, float dt);
    float SwordDashClearance(const Player& player, float max_distance) const;
    void AdvanceSwordDash(Player& player, float elapsed);
    void SpawnHeavyStrikeDebris(Vector2 center, float radius, int player_id);
    bool HasActiveGrapple(int player_id) const;
    bool IsGrappleVisible(const GrapplingHook& hook, int viewer_team) const;
    enum class GrappleTrigger { OffHand, WeaponMastery };
    bool TryStartGrapplingHook(Player& player, Vector2 target_world,
                               GrappleTrigger trigger = GrappleTrigger::OffHand);
    void SpawnDamagePopup(Vector2 world_pos, int amount, bool is_heal = false, int player_id = -1);
    struct DamageApplicationOptions {
        DamageApplicationOptions(bool play_hit_sound_in = true, bool show_hit_effects_in = true)
            : play_hit_sound(play_hit_sound_in), show_hit_effects(show_hit_effects_in) {}
        bool play_hit_sound;
        bool show_hit_effects;
    };
    bool ApplyDamageToPlayer(Player& target, int attacker_player_id, int damage, const char* source,
                             bool count_kill_for_attacker,
                             std::optional<Vector2> damage_world_pos = std::nullopt,
                             DamageApplicationOptions options = {});
    void HandlePlayerDeath(Player& victim, int killer_player_id, bool count_kill_for_attacker);
    bool IsZoneEnabled() const;
    bool IsOutsideArena(Vector2 world_pos) const;
    Vector2 ClampToArenaWithBuffer(Vector2 world_pos, float buffer_tiles) const;
    Vector2 ComputeRespawnPosition(const Player& player) const;

    bool TryPlaceRune(Player& player, Vector2 world_mouse);
    bool TryPlaceFireStormDummy(Player& player, const GridCoord& cell);
    bool IsVolatileCastCellForPlayer(const Player& player, const GridCoord& cell) const;
    float GetRunePlacementManaCost(const Player& player, RuneType rune_type, const GridCoord& cell,
                                   bool* out_volatile_cast = nullptr) const;
    void SpawnVolatileCastCasterFx(int player_id);
    void UpdateVolatileCastCasterFx(float dt);
    void ConvertRuneToFireStorm(Rune& rune, int caster_player_id, int caster_team, bool temporary, bool source_rune);
    void BeginFireStormRuneRevert(Rune& rune, bool restore_after_death);
    void FinalizeFireStormRuneDeath(Rune& rune);
    void SpawnFireStormConvertedRuneAtCell(int owner_player_id, int owner_team, const GridCoord& cell, bool source_rune);
    void SpawnStormArcVisuals(const FireStormCast& cast);
    void SpawnStormArcSparkParticle(Vector2 world_pos, float visual_z);
    void SpawnFireSpiritSparkParticle(Vector2 world_pos, Vector2 travel_dir);
    void SpawnFireWaveSegments(const FireWaveStartMessage& wave, int damage);
    void ActivateEmbersTouchedByFireWaveSegment(const FireWaveSegment& segment, Vector2 center, float radius);
    void SpawnOrRefreshEmbersTileModifier(const FireWaveSegment& segment, const GridCoord& cell);
    void SpawnFireStormDummyAtCell(int owner_player_id, int owner_team, const GridCoord& cell,
                                   float idle_lifetime_seconds);
    int SpawnEarthRootsGroup(int owner_player_id, int owner_team, const GridCoord& center_cell);
    void RebuildAltarsFromMapObjects();
    void UpdateAltars(float dt);
    void CheckSpellPatterns(const RunePlacedEvent& event);

    bool IsTileRunePlaceable(const GridCoord& cell) const;
    bool IsCellOccupiedByRune(const GridCoord& cell) const;
    bool IsCellOccupiedByFireStormDummy(const GridCoord& cell) const;
    bool IsPlayerBeingPulled(int player_id) const;
    bool IsRuneAvailableToPlayer(const Player& player, RuneType rune_type) const;
    bool IsCastleEquippableRune(RuneType rune_type) const;
    int GetRuneRequiredCastleLevel(RuneType rune_type) const;
    int GetCastleLoadoutCapacity(int castle_level) const;
    int GetUsedCastleLoadoutPoints(const Player& player) const;
    bool SetCastleWeaponMastery(Player& player, bool equipped);
    bool SetCastleStatUpgrades(Player& player, StatUpgrades upgrades);
    bool UnequipCastleLoadout(Player& player);
    float GetCastleEnergyRequirementForLevel(int castle_level) const;
    int ComputeCastleLevel(float total_energy, float* out_energy_into_current_level = nullptr,
                           float* out_energy_needed_for_next_level = nullptr) const;
    const CastleState* FindCastleById(int id) const;
    CastleState* FindCastleById(int id);
    const CastleState* FindCastleByTeam(int team) const;
    CastleState* FindCastleByTeam(int team);
    const CastleState* GetAlliedCastleForPlayer(const Player& player) const;
    bool IsPlayerWithinCastleRange(const Player& player, const CastleState& castle) const;
    Vector2 GetCastleChargePortWorld(const CastleState& castle) const;
    void RefreshCastleDerivedState(CastleState& castle);
    void AddCastleEnergy(CastleState& castle, Player* contributor, double energy);
    void InitializeCastlesFromSpawnPoints();
    void NormalizePlayerRuneLoadout(Player& player) const;
    bool EquipRuneToCastleLoadout(Player& player, RuneType rune_type, int castle_level);
    bool UnequipRuneFromCastleLoadout(Player& player, RuneType rune_type);
    bool IsCastleManagedRuneSlot(int slot_index) const;
    bool IsCastleCharging(int castle_id) const;
    void OpenLocalInventoryUiForCurrentContext();
    void CloseLocalInventoryUi();

    GridCoord WorldToCell(Vector2 world) const;
    Vector2 CellToWorldCenter(const GridCoord& cell) const;

    Player* FindPlayerById(int id);
    const Player* FindPlayerById(int id) const;
    FireSpirit* FindFireSpiritById(int id);
    const FireSpirit* FindFireSpiritById(int id) const;
    MapObjectInstance* FindMapObjectById(int id);
    const MapObjectInstance* FindMapObjectById(int id) const;
    const ObjectPrototype* FindObjectPrototype(const std::string& prototype_id) const;
    void RebuildMapObjectsFromSeeds();
    int SpawnObjectInstanceAtCell(const std::string& prototype_id, const GridCoord& cell, int forced_id = -1);
    int SpawnDroppedEquipmentItem(const std::string& prototype_id, const GridCoord& cell,
                                  std::optional<int> blocked_player_id = std::nullopt);
    void RegisterPickupBlockForDroppedObject(int object_instance_id, int blocked_player_id, Vector2 origin_world,
                                             float unlock_radius);
    bool CanTargetPickup(const Player& player, const MapObjectInstance& object) const;
    bool CanPlayerPickUpObject(const Player& player, const MapObjectInstance& object) const;
    void UpdateDroppedItemPickupBlocks();
    bool ApplyObjectDamage(int object_instance_id, int amount, int source_player_id, const char* source,
                           std::optional<Vector2> damage_world_pos = std::nullopt, DamageApplicationOptions options = {});
    bool TryConsumeObject(int object_instance_id, int player_id);
    bool TryActivateItemSlot(Player& player, int slot_index);
    bool TryActivateItemById(Player& player, const std::string& prototype_id);
    void ApplyImmediateHeal(Player& player, int amount);
    void ApplyImmediateManaRestore(Player& player, int amount);
    void CancelRegenerationStatuses(Player& player);
    void CancelInventoryDrag(Player& player, bool drop_to_world_if_unresolved = false);
    void BeginInventoryDrag(Player& player, SlotFamily family, int slot_index);
    void DropInventoryDrag(Player& player, SlotFamily family, int slot_index);
    void QueueLocalInventorySync(const Player& player);
    void ApplyInventoryLayoutSync(Player& player, const ClientActionMessage& action);
    void RequestLocalWorldDrop(Player& player, SlotFamily family, int slot_index, bool single_instance);
    bool TryDropSlotToWorld(Player& player, SlotFamily family, int slot_index, bool single_instance);
    StatusEffectInstance& AddRegenerationStatus(Player& player, float duration_seconds, float amount_per_second);
    void AddManaRegenerationStatus(Player& player, float duration_seconds, float amount_per_second);
    void ApplyMaimed(Player& target, int attacker_id);
    void DamageMaimedMovement(Player& player, Vector2 start);
    void AddStunnedStatus(Player& player, float duration_seconds);
    void AddFrozenStatus(Player& player, float duration_seconds);
    void RefreshOrAddRootedStatus(Player& player, int source_id);
    void RefreshOrAddBurningStatus(Player& player, int source_id, int origin_id, int owner_id);
    void SpawnIceShardDeathParticle(Vector2 position, Vector2 travel_velocity);
    void SpawnIceWaveShardSnowParticle(const Projectile& projectile);
    void SpawnFrozenStatusSnowParticle(const Player& player);
    void SpawnIceWallHealSnowBurst(const IceWallPiece& wall, int healed_amount);
    void RebuildInfluenceZones();
    int SpawnCompositeEffect(const std::string& effect_id, Vector2 origin_world);
    float GetCompositeEffectDurationSeconds(const std::string& effect_id) const;

    void RenderWorld();
    void RenderMap();
    void RenderMapForeground();
    void RenderGroundMapObjects();
    void RenderParticleInstance(const Particle& particle);
    void RenderTopLayerParticles();
    void EnsureMapObjectRenderCaches();
    void MarkMapObjectRenderCachesDirty();
    void ClearMapObjects();
    void IndexMapObject(size_t index);
    void RebuildMapObjectIndexLookup();
    void EnsureWorldLayerRenderTarget();
    void EnsureFireSpiritTrailRenderTarget();
    void EnsureShadowLayerRenderTarget();
    void UpdateObjectShadowLayer();
    void DrawObjectShadowLayer();
    void RenderFireSpiritTrailGeometry(bool debug_trail_geometry);
    void RenderFireSpiritTrailTarget();
    void DrawFireSpiritTrailLayer();
    enum class DepthSortedRenderPass {
        UnderInfluenceOverlay,
        OverInfluenceOverlay,
    };
    void RenderNonTerrainDepthSorted(DepthSortedRenderPass pass);
    void RenderInfluenceZoneOverlay();
    void RenderInfluenceZoneAnimatedTiles();
    bool ShouldRenderInfluenceTeam(int team) const;
    bool IsInfluenceZoneSystemEnabled() const;
    void RenderRunes();
    void RenderIceWalls();
    void RenderPlayerOverlays();
    void RenderPlayerOverheadUi(const Player& player, Vector2 draw_pos);
    void RenderOverheadResourceBar(const Rectangle& bar, float value, float max_value, Color fill_color,
                                   float damage_edge = 0.0f) const;
    void RenderMeleeAttacks();
    void RenderGrapplingHooks();
    void RenderProjectile(const Projectile& projectile);
    Color StaffColor(RuneType element) const;
    void RenderStaffWave(int owner_id, Vector2 pivot, float rotation, float seconds) const;
    void RenderStaffOrb(const StaffOrb& orb) const;
    void RenderStaffBurn(Vector2 position, int id, float opacity = 1.f) const;
    void RenderStaffShine(int player_id, Vector2 position, const Texture2D& texture,
                          Rectangle source, Rectangle destination, Vector2 origin, float rotation) const;
    float BreachVisualAge(const BreachCast& cast) const;
    void RenderBreach(const BreachCast& cast) const;
    void RenderBreachDamage(const BreachCast& cast) const;
    void RenderRollingBands() const;
    void UpdateRollingBandTrails();
    void DrawMaimTrails();
    void DrawSwordHaste(Vector2 pos, int player_id, unsigned char opacity) const;
    void LoadWideSwingFx();
    Texture2D wide_swing_fx_{};
    struct MaimStain { Vector2 pos; float time; int variant; };
    std::deque<MaimStain> maim_stains_;
    std::unordered_map<int, Vector2> maim_last_positions_;
    void RenderRollingBandTrail(const Player& player, Vector2 position) const;
    struct BandTrailSample {
        float time;
        Vector2 position;
        Rectangle frame;
        float rotation;
    };
    std::unordered_map<int, std::deque<BandTrailSample>> band_trails_;
    void RenderFireBoltImpactTrail(const FireBoltImpactTrail& trail);
    void RenderParticles();
    void RenderDamagePopups();
    void RenderRunePlacementOverlay();
    void RenderLocalGrapplingPreview();
    void RenderDebugCollisionOverlay();
    void RenderZoneFillOverlay();
    void RenderZoneBorderOverlay();
    void RenderMapBoundsFadeOverlay();
    void RenderBottomHud();
    bool RenderCastleLoadout(Player& player, const CastleState& castle, float hud_y);
    void RenderConsoleLog() const;
    void RenderChatInput() const;
    void RenderFpsCounter();
    void RenderNetworkDebugPanel();
    void RenderGameMenu();
    void RenderMapLoadingScreen() const;
    void UpdateCameraTarget();
    Vector2 GetRenderPlayerPosition(int player_id) const;
    bool IsWorldPointInsideCameraView(Vector2 world_pos) const;
    float GetPlayerMovementSpeedMultiplier(const Player& player) const;
    float GetPlayerRuneCastRangeWorld(const Player& player) const;
    float GetPlayerGrapplingRangeWorld(const Player& player) const;
    float GetPlayerBaseAcceleration(const Player& player) const;
    float GetPlayerAccelerationMultiplier(const Player& player) const;
    bool CanPlayerStartGrapplingPreview(const Player& player) const;
    void PlaySfxIfVisible(const Sound& sound, bool loaded, Vector2 world_pos) const;
    bool HasVisibleIdleFireStormDummy() const;
    bool HasVisibleEmbers() const;
    float GetVisualSimulationTimeSeconds() const;
    Vector2 GetFireFlowerSpiritWorldPoint(const MapObjectInstance& flower, int offset_x, int offset_y) const;
    Vector2 EvaluateFireSpiritRenderWorld(const FireSpirit& spirit, float simulation_time_seconds,
                                          float* out_arc_height = nullptr) const;
    void UpdateFireSpiritTrail(FireSpirit& spirit, float dt, float simulation_time_seconds);
    void SpawnPlayerAttachedAnimation(int player_id, const std::string& animation_key, float offset_x, float offset_y);
    void LoadAudioAssets();
    void UnloadAudioAssets();
    void UpdateAudioFrame();
    void UpdateChargingLoopAudio();
    void UpdateEmbersLoopAudio();
    void UpdateHealingFieldAudio(float dt);
    struct ObjectAudioLoop {
        Music stream{};
        bool loaded = false;
        float gain = 0.0f;
        float pan = 0.0f;
    };
    struct LoopSources {
        float target = 0.0f;
        float pan = 0.0f;
        float weight = 0.0f;
        void Add(Vector2 screen);
    };
    void UpdateSpatialLoop(ObjectAudioLoop& loop, const LoopSources& sources, float volume, float dt, float fade);
    void UpdateObjectAudioLoop(ObjectAudioLoop& loop, const std::vector<size_t>& indices, float volume, float dt);
    enum class CrystalCue { None, Start, Merge, Form, Crack, Shatter };
    static CrystalCue AdvanceCrystalCue(const MapObjectInstance& crystal, CrystalCue& last);
    void UpdateManaCrystalAudio(float dt);
    void UpdateHotEarthAudio(float dt);
    void UpdateBreachAudio(float dt);
    void UpdateRollingBandAudio(float dt);
    void UpdateLocalFootstepAudio();
    Vector2 GetRenderGrapplingHookHeadPosition(int hook_id, Vector2 fallback) const;
    Vector2 GetRenderFireSpiritPosition(int spirit_id, Vector2 fallback) const;
    Vector2 GetRenderFireWaveCenterPosition(int segment_id, Vector2 fallback) const;
    float GetRemoteFireSpiritVisualSimulationTime(int spirit_id, float fallback_simulation_time_seconds) const;
    float GetRemoteFireWaveVisualSimulationTime(int source_spirit_id, float fallback_simulation_time_seconds) const;
    void EnsureRemoteFireWaveVisual(const FireWaveStartMessage& message, float simulation_time_seconds);
    void EnsurePredictedRemoteFireWaveVisual(const FireSpirit& spirit, float simulation_time_seconds);
    void ApplyRemoteFireSpiritLaunchVisual(FireSpirit& spirit, float simulation_time_seconds) const;
    bool TryGetRemoteFireSpiritLaunchVisual(int spirit_id, FireSpiritLaunchMessage* out_message) const;
    bool TryGetRemoteFireWaveStartVisual(int source_spirit_id, FireWaveStartMessage* out_message) const;
    const ActiveModularAttackVisual* FindActiveModularAttackVisual(int player_id) const;
    float GetPlayerLockedMeleeAimRadians(const Player& player) const;
    float GetPlayerAttackVisualRotationDegrees(const Player& player) const;
    void LoadMapGraphics();
    void UnloadMapGraphics();
    void LoadRenderShaders();
    void UnloadRenderShaders();
    void UpdateDamageFlashVisuals(float dt);
    struct OccluderReveals {
        std::array<Vector4, Constants::kOccluderRevealMaxCircles> circles{};
        int count = 0;
        bool overflow = false;
    };
    OccluderReveals GatherOccluderReveals(Rectangle world_dst, float sort_y, bool grass = false);
    void RenderGrassBatch(size_t first, size_t end);
    void BeginMaskedOccluder(Rectangle src, const OccluderReveals& reveals, float inside_alpha);
    void RenderManaCrystalEffects(const MapObjectInstance& object, Rectangle dst, int max_hp,
                                  const OccluderReveals& reveals);
    bool DrawMaskedOccluder(Rectangle world_dst, Texture2D texture, Rectangle src, const OccluderReveals& reveals);
    void DrawWorldLayerWithZonePostProcess();
    bool RenderModularTreeObject(const MapObjectInstance& object, const ObjectPrototype& proto, float sort_y);
    bool RenderSceneryShadow(const MapObjectInstance& object, const ObjectPrototype& proto, Rectangle view);
    bool DrawWindAnimatedMapObject(const MapObjectInstance& object, const ObjectPrototype& proto, const Texture2D& texture,
                                   Rectangle src, Rectangle dst);
    Rectangle GetMapObjectSpriteRect(const MapObjectInstance& object, const ObjectPrototype* proto, float sprite_width,
                                     float sprite_height, float visual_scale = 1.0f, bool snap = true) const;
    std::string ResolveMapObjectAnimation(const MapObjectInstance& object, const ObjectPrototype& proto,
                                          const SpriteMetadataLoader& metadata, float* out_anim_time = nullptr) const;
    float GetMapObjectAnimationDurationSeconds(const ObjectPrototype& proto, const std::string& animation_name) const;
    Rectangle GetMapObjectCollisionAabb(const MapObjectInstance& object, const ObjectPrototype* proto) const;

    static FacingDirection AimToFacing(Vector2 aim);
    static const char* FacingToSpriteFacing(FacingDirection facing);
    const AttackProfile* GetPrimaryAttack(const Player& player) const;
    const MobilityProfile* GetEquippedMobility(const Player& player) const;
    void UpdateActiveModularAttackVisuals(float dt);
    std::vector<std::string> GetEquippedModularLayers(const Player& player) const;
    std::string ResolveSwordAttackModularTag(const Player& player) const;
    std::string ResolvePrimaryWeaponAttackModularTag(const Player& player) const;
    Vector2 ResolveHammerImpactWorldPosition(const Player& player) const;
    float GetModularTagFrameStartSeconds(const std::string& tag_name, int frame_index, std::string* out_layer_name = nullptr) const;
    void PlayMeleeSwingSfx(const AttackProfile* attack, Vector2 position) const;
    std::string ResolvePlayerModularAnimationName(const Player& player) const;
    std::string ResolvePlayerModularTag(const Player& player) const;
    float ResolvePlayerModularTime(const Player& player) const;
    float GetPlayerDamageFlashAmount(const Player& player) const;
    float GetObjectDamageFlashAmount(const MapObjectInstance& object) const;
    Rectangle GetPlayerCollisionRect(const Player& player) const;
    Rectangle GetPlayerCollisionRect(Vector2 center) const;
    float GetPlayerCollisionSupportDistance(Vector2 direction) const;
    Vector2 GetPlayerMeleeRotationOrigin(const Player& player) const;
    bool LoadModularTreeAssetMetadata();
    Rectangle GetModularTreeSpriteRect(const MapObjectInstance& object, const char* layer_name = "trunk") const;
    float GetMapObjectWindPhaseOffset(const MapObjectInstance& object) const;
    bool TryEquipItem(Player& player, const std::string& item_id);
    void RegisterSpellRuntimes();
    bool CastRuntimeSpell(const SpellRuntimeMatch& match);
    Rectangle GetPlayerSpriteRect(Vector2 draw_pos, const std::string& layer_name = "main") const;
    void RenderPlayerModularLayers(const Player& player, Vector2 draw_pos, bool attack_fx_only = false) const;
    void RenderPlayerAttachedAnimation(const std::string& animation_key, float age_seconds, float offset_x,
                                       float offset_y, Vector2 draw_pos, Color tint = WHITE) const;
    std::string GetClientLobbyStatusText() const;
    std::string GetPlayerDisplayName(int player_id) const;
    Rectangle GetCameraWorldCullRect(float padding_world = 0.0f) const;
    void GetVisibleCellBounds(int padding_cells, int* out_min_x, int* out_min_y, int* out_max_x, int* out_max_y) const;
    void RebuildStaticRenderCaches();

    ConfigManager config_manager_;
    PlaytestLog playtest_log_;
    double report_copied_until_ = 0.0;
    bool using_valve_transport_ = false;
    void SamplePlaytest(bool force = false);
    ControlsManager controls_manager_;
    ControlsBindings controls_bindings_;
    UserSettings settings_;
    MapLoader map_loader_;
    ObjectsDatabase objects_database_;
    CompositeEffectsLoader composite_effects_loader_;
    SpriteMetadataLoader sprite_metadata_;
    SpriteMetadataLoader sprite_metadata_tall_;
    SpriteMetadataLoader sprite_metadata_96x96_;
    SpriteMetadataLoader sprite_metadata_128x128_;
    ModularCharacterAsset modular_player_asset_;
    ModularCharacterAsset modular_tree_asset_;
    SpellPatternLoader spell_patterns_;
    EquipmentRegistry equipment_registry_;
    HitShapeLibrary hit_shape_library_;
    LootTableLibrary loot_table_library_;
    SpellRuntimeRegistry spell_runtime_registry_;
    SmokeEmitter smoke_emitter_;

    struct LoadedSfx {
        Sound sound = {};
        bool loaded = false;
    };

    GameState state_;
    EventQueue event_queue_;
    MostKillsMode most_kills_mode_;
    CastleChargeMode castle_charge_mode_;
    BaseMode& CurrentMode() {
        if (state_.match.mode_type == MatchModeType::CastleCharge) return castle_charge_mode_;
        return most_kills_mode_;
    }

    NetworkManager network_manager_;
    std::unique_ptr<IDiscoveryService> discovery_service_;

    AppScreen app_screen_ = AppScreen::MainMenu;
    Camera2D camera_ = {};
    std::unordered_map<int, ClientInputMessage> latest_remote_inputs_;
    std::unordered_map<int, Vector2> render_player_positions_;
    std::unordered_map<int, Vector2> render_grappling_hook_head_positions_;
    std::unordered_map<int, std::string> known_player_names_;
    struct ActiveModularAttackVisual {
        std::string tag;
        MasteryAction mastery = MasteryAction::None;
        std::string weapon_item_id;
        std::string hit_shape_id;
        std::vector<std::string> equipped_layers;
        bool uses_wave_fx = false;
        float playback_speed = 1.0f;
        float active_window_seconds = 0.0f;
        float last_active_remaining = 0.0f;
        float swing_time_seconds = 0.0f;
        float elapsed_seconds = 0.0f;
        float duration_seconds = 0.0f;
        float snapped_angle_radians = 0.0f;
        float locked_target_angle_radians = 0.0f;
        float impact_time_seconds = 0.0f;
        float recovery_start_time_seconds = 0.0f;
        float attack_end_time_seconds = 0.0f;
        bool uses_continuous_orientation = false;
        bool swing_event_played = false;
        bool impact_event_played = false;
    };
    std::unordered_map<int, ActiveModularAttackVisual> active_modular_attack_visuals_;
    struct HammerImpactEffect {
        Vector2 world_pos = {0.0f, 0.0f};
        bool heavy = false;
        float age_seconds = 0.0f;
        float duration_seconds = 0.0f;
        bool alive = true;
    };
    struct StormArcVisual {
        int cast_id = -1;
        Vector2 start_world = {0.0f, 0.0f};
        Vector2 end_world = {0.0f, 0.0f};
        float elapsed_seconds = 0.0f;
        float duration_seconds = 0.0f;
        float peak_height = 0.0f;
        float rotation_degrees = 0.0f;
        float next_spark_emit_seconds = 0.0f;
        bool alive = true;
    };
    std::vector<HammerImpactEffect> hammer_impact_effects_;
    std::vector<StormArcVisual> storm_arc_visuals_;
    struct FireWaveDamageLedger {
        int damage = 0;
        const char* cause = "fire_spirit_wave";
        std::unordered_set<int> damaged_player_ids;
        std::unordered_set<int> damaged_object_ids;
    };
    struct PendingFireExplosion {
        FireWaveStartMessage wave;
        double arrival_seconds = 0.0;  // Match time on the host, monotonic local time on a client.
    };
    std::vector<PendingFireExplosion> pending_fire_explosions_;
    struct FireFlowerRuntimeState {
        float send_cooldown_remaining = 0.0f;
        float spawn_cooldown_remaining = 0.0f;
        std::vector<int> owned_spirit_ids;
    };
    std::unordered_map<int, FireFlowerRuntimeState> fire_flower_runtime_states_;
    std::unordered_map<int, FireWaveDamageLedger> fire_wave_damage_ledgers_;
    std::unordered_map<int, std::unordered_set<int64_t>> fire_wave_ember_activation_ledgers_;
    std::unordered_map<int, bool> fire_storm_cast_impact_triggered_;
    std::unordered_map<int, bool> fire_storm_cast_arcs_spawned_;
    std::unordered_map<int, bool> fire_storm_cast_conversion_sfx_triggered_;
    struct ConsoleEntry {
        ConsoleMessage message;
        float age_seconds = 0.0f;
    };
    std::vector<ConsoleEntry> console_entries_;
    std::unordered_map<int, PlayerActionState> previous_player_action_states_;
    struct PlayerAttachedAnimation {
        int player_id = -1;
        std::string animation_key;
        float age_seconds = 0.0f;
        float duration_seconds = 0.0f;
        float offset_x = 0.0f;
        float offset_y = 0.0f;
    };
    std::vector<PlayerAttachedAnimation> player_attached_animations_;
    std::unordered_map<int, HealthDamageBar> health_bars_;
    std::unordered_map<int, float> player_damage_flash_remaining_;
    std::unordered_map<int, int> previous_object_hp_;
    std::unordered_map<int, float> object_damage_flash_remaining_;
    std::unordered_map<int, float> rooted_unit_damage_accumulators_;
    std::vector<float> castle_level_energy_requirements_ = {100.0f, 300.0f, 600.0f, 1000.0f};
    struct StaticDecorationRenderItem {
        float sort_y = 0.0f;
        size_t decoration_index = 0;
    };
    std::vector<std::vector<StaticDecorationRenderItem>> static_decoration_render_chunks_;
    // Render caches store direct vector indices so world rendering stays O(N) instead of
    // repeatedly resolving object ids through a linear scan.
    struct FlatRenderItem {
        size_t object_index;
        Rectangle dst;
        const ObjectPrototype* prototype;
        const SpriteMetadataLoader* metadata;
    };
    std::vector<FlatRenderItem> flat_render_items_;
    std::vector<size_t> hot_earth_emitter_indices_;
    std::vector<size_t> water_plant_indices_;
    std::vector<size_t> ysorted_map_object_indices_;
    std::vector<size_t> shadow_map_object_indices_;
    std::vector<size_t> consumable_map_object_indices_;
    std::vector<uint8_t> rune_preview_blocked_;
    // Both lookups are needed in headless matches as well as by the renderer.
    std::unordered_map<int, size_t> map_object_index_by_id_;
    std::vector<size_t> mana_crystal_indices_;
    bool rolling_band_obstacles_changed_ = false;
    int static_decoration_chunk_cols_ = 0;
    int static_decoration_chunk_rows_ = 0;
    bool map_object_render_caches_dirty_ = true;

    struct RemotePositionSample {
        double time_seconds = 0.0;
        Vector2 pos = {0.0f, 0.0f};
    };
    struct RemoteFireSpiritLaunchVisual {
        FireSpiritLaunchMessage message;
        bool snapshot_confirmed = false;
        double local_start_time_seconds = 0.0;
    };
    struct RemoteFireWaveStartVisual {
        FireWaveStartMessage message;
        bool snapshot_confirmed = false;
        double local_start_time_seconds = 0.0;
    };
    std::unordered_map<int, std::deque<RemotePositionSample>> remote_position_samples_;
    std::unordered_map<int, std::deque<RemotePositionSample>> grappling_head_position_samples_;
    std::unordered_map<int, std::deque<RemotePositionSample>> fire_spirit_position_samples_;
    std::unordered_map<int, std::deque<RemotePositionSample>> fire_wave_center_position_samples_;
    std::unordered_map<int, RemoteFireSpiritLaunchVisual> remote_fire_spirit_launch_visuals_;
    std::unordered_map<int, RemoteFireWaveStartVisual> remote_fire_wave_start_visuals_;
    std::deque<ClientInputMessage> pending_local_prediction_inputs_;
    Vector2 local_knockback_render_offset_ = {};

    int local_input_tick_ = 0;
    int local_input_seq_ = 0;
    int host_server_tick_ = 0;
    double last_snapshot_simulation_time_seconds_ = 0.0;
    double last_snapshot_received_local_time_seconds_ = 0.0;
    double snapshot_accumulator_ = 0.0;
    double lobby_broadcast_accumulator_ = 0.0;
    int winning_team_ = -1;
    bool showing_match_statistics_ = false;
    float post_match_seconds_ = 0.f;
    std::optional<Vector2> pending_post_match_click_;
    std::optional<AppScreen> pending_result_exit_;
    std::unordered_map<int, Vector2> render_fire_spirit_positions_;
    std::unordered_map<int, Vector2> render_fire_wave_center_positions_;

    char player_name_buffer_[64] = {};
    MainMenuState main_menu_;
    NetworkEndpoint room_endpoint_;
    double code_copied_until_ = 0.0;
    double map_load_started_at_ = 0.0;
    std::vector<LobbyPlayerInfo> lobby_players_;
    std::string room_label_;
    struct LobbyMapEntry {
        std::string key;
        std::string label;
        std::string resolved_path;
    };
    std::vector<LobbyMapEntry> lobby_map_catalog_;
    int lobby_selected_map_index_ = 0;
    bool lobby_map_dropdown_edit_mode_ = false;
    int lobby_preview_generation_ = 0;
    int applied_lobby_preview_generation_ = -1;
    std::string lobby_selected_map_key_;
    std::string lobby_selected_map_label_ = "(no maps)";
    std::string applied_lobby_preview_map_key_;
    std::vector<uint8_t> lobby_preview_png_bytes_;
    std::string lobby_preview_status_text_ = "Preview unavailable";
    Texture2D lobby_map_preview_texture_ = {};
    bool has_lobby_map_preview_texture_ = false;
    std::string resolved_map_path_;
    std::string resolved_default_map_path_;
    std::string resolved_host_selected_map_path_;
    std::string resolved_objects_config_path_;
    std::string resolved_composite_effects_path_;
    std::string resolved_sprite_metadata_path_;
    std::string resolved_sprite_metadata_tall_path_;
    std::string resolved_sprite_metadata_96x96_path_;
    std::string resolved_sprite_metadata_128x128_path_;
    std::string resolved_modular_player_main_path_;
    std::string resolved_modular_player_shadow_path_;
    std::string resolved_modular_tree_canopy_background_path_;
    std::string resolved_modular_tree_trunk_path_;
    std::string resolved_modular_tree_canopy_foreground_path_;
    std::string resolved_modular_tree_shadow_path_;
    std::string resolved_modular_tree_outline_mask_path_;
    std::string resolved_modular_tree_asset_metadata_path_;
    std::string resolved_spell_pattern_path_;
    std::string resolved_castle_level_requirements_path_;
    std::string resolved_equipment_profiles_path_;
    std::string resolved_hit_shapes_path_;
    std::string resolved_loot_tables_path_;
    std::string resolved_occluder_reveal_shader_path_;
    std::string resolved_water_gradient_shader_path_;
    std::string resolved_zone_post_process_shader_path_;
    std::string resolved_zone_fill_overlay_shader_path_;
    std::string resolved_zone_border_overlay_shader_path_;
    std::string resolved_map_bounds_fade_shader_path_;
    std::string resolved_influence_zone_overlay_shader_path_;
    std::string resolved_damage_flash_shader_path_;
    std::string resolved_tree_composite_shader_path_;
    std::string resolved_tree_composite_no_reveal_shader_path_;
    std::string resolved_tree_wind_shader_path_;
    std::string main_menu_status_message_;
    bool main_menu_status_is_error_ = false;
    double connect_attempt_start_seconds_ = 0.0;
    MatchModeType lobby_mode_type_ = MatchModeType::MostKillsTimed;
    int lobby_round_time_seconds_ = Constants::kDefaultMatchDurationSeconds;
    int lobby_best_of_target_kills_ = Constants::kDefaultBestOfTargetKills;
    bool lobby_zone_enabled_ = true;
    bool lobby_allow_cheats_ = false;
    float lobby_shrink_tiles_per_second_ = Constants::kDefaultShrinkTilesPerSecond;
    float lobby_shrink_start_seconds_ = Constants::kDefaultShrinkStartSeconds;
    float lobby_min_arena_radius_tiles_ = Constants::kDefaultMinArenaRadiusTiles;
    struct PendingMapTransfer {
        int transfer_id = 0;
        std::string map_key;
        std::string map_filename;
        uint32_t total_bytes = 0;
        uint32_t chunk_count = 0;
        uint32_t checksum = 0;
        std::vector<std::vector<uint8_t>> chunks;
        std::vector<bool> received_chunks;
        size_t received_bytes = 0;
        bool complete_received = false;
    };
    std::optional<PendingMapTransfer> pending_client_map_transfer_;
    int next_map_transfer_id_ = 1;
    int expected_match_transfer_id_ = 0;
    std::string expected_match_map_key_;
    std::string map_loading_status_text_ = "Waiting for map transfer...";

    float render_time_seconds_ = 0.0f;
    Vector2 modular_tree_anchor_pixels_ = {0.0f, 0.0f};
    bool has_modular_tree_anchor_pixels_ = false;
    bool force_windowed_launch_ = false;
    bool request_app_exit_ = false;
    bool show_network_debug_panel_ = false;
    bool network_debug_panel_minimized_ = false;
    int hovered_world_rune_id_ = -1;
    float world_rune_hover_seconds_ = 0;
    bool in_game_menu_open_ = false;
    enum class GameMenuPage {
        Home,
        Settings,
        Audio,
        Video,
        Gameplay,
        Controls,
        Debug,
    };
    void BackFromGameMenu();
    int rebinding_action_ = -1;
    int dragging_volume_ = -1;
    GameMenuPage game_menu_page_ = GameMenuPage::Home;
    enum class InventoryUiMode {
        Closed,
        Inventory,
        CastleLoadout,
    };
    InventoryUiMode local_inventory_ui_mode_ = InventoryUiMode::Closed;
    bool pending_open_initial_loadout_ui_ = false;
    bool last_sent_inventory_open_ = false;
    bool last_sent_primary_held_ = false;

    bool pending_primary_pressed_ = false;
    bool pending_grappling_pressed_ = false;
    bool grappling_preview_armed_ = false;
    float grappling_preview_started_time_ = 0.0f;
    bool pending_escape_pressed_ = false;
    bool pending_enter_pressed_ = false;
    bool pending_enter_shift_down_ = false;
    bool pending_backspace_pressed_ = false;
    std::string pending_text_input_;
    bool escape_pressed_this_update_ = false;
    bool enter_pressed_this_update_ = false;
    bool enter_shift_down_this_update_ = false;
    bool backspace_pressed_this_update_ = false;
    std::string text_input_this_update_;
    bool chat_input_active_ = false;
    std::string chat_input_buffer_;
    int last_match_countdown_announcement_seconds_ = 11;
    int pending_select_rune_slot_ = -1;
    int pending_activate_item_slot_ = -1;
    bool pending_toggle_inventory_mode_ = false;
    bool pending_drop_main_weapon_ = false;
    bool pending_world_drop_request_ = false;
    SlotFamily pending_world_drop_family_ = SlotFamily::Item;
    int pending_world_drop_slot_index_ = -1;
    bool pending_world_drop_single_instance_ = false;
    std::optional<Player> pending_local_inventory_sync_;
    bool pending_local_inventory_sync_dirty_ = false;
    int pending_local_inventory_sync_seq_ = 0;
    struct PendingObjectSpawn {
        std::string prototype_id;
        GridCoord cell;
        std::optional<int> blocked_player_id = std::nullopt;
        int reserved_object_id = -1;
        std::optional<int> owner_player_id = std::nullopt;
        std::optional<int> owner_team = std::nullopt;
    };
    std::vector<PendingObjectSpawn> pending_object_spawns_;
    struct DroppedItemPickupBlock {
        int object_instance_id = -1;
        int blocked_player_id = -1;
        Vector2 origin_world = {0.0f, 0.0f};
        float unlock_radius = 0.0f;
    };
    std::unordered_map<int, DroppedItemPickupBlock> dropped_item_pickup_blocks_;
    std::unordered_map<int, int> castle_charge_lightning_effect_ids_;
    std::unordered_map<std::string, int> loot_quota_remaining_;
    int next_predicted_entity_id_ = -1;
    std::mt19937 rng_;
    std::mt19937 visual_rng_;
    MenuLogo menu_logo_;
    MenuBackground menu_background_;
    RenderTexture2D world_layer_target_ = {};
    bool has_world_layer_target_ = false;
    RenderTexture2D fire_spirit_trail_target_ = {};
    bool has_fire_spirit_trail_target_ = false;
    RenderTexture2D fire_spirit_trail_lowres_target_ = {};
    bool has_fire_spirit_trail_lowres_target_ = false;
    RenderTexture2D shadow_layer_target_ = {};
    bool has_shadow_layer_target_ = false;
    Shader occluder_reveal_shader_ = {};
    bool has_occluder_reveal_shader_ = false;
    StaticShadows static_shadows_;
    water::MapWater map_water_;
    TallGrassRenderer tall_grass_;
    Shader water_gradient_shader_ = {};
    bool has_water_gradient_shader_ = false;
    Shader zone_post_process_shader_ = {};
    bool has_zone_post_process_shader_ = false;
    Shader zone_fill_overlay_shader_ = {};
    bool has_zone_fill_overlay_shader_ = false;
    Shader zone_border_overlay_shader_ = {};
    bool has_zone_border_overlay_shader_ = false;
    Shader map_bounds_fade_shader_ = {};
    bool has_map_bounds_fade_shader_ = false;
    Shader influence_zone_overlay_shader_ = {};
    bool has_influence_zone_overlay_shader_ = false;
    Shader firebolt_trail_shader_ = {};
    SpriteTeleportRenderer teleport_renderer_;
    int firebolt_rect_loc_ = -1;
    int firebolt_frame_loc_ = -1;
    int firebolt_fade_axis_loc_ = -1;
    Shader damage_flash_shader_ = {};
    Shader band_trail_shader_{};
    Shader staff_shine_shader_{};
    int staff_shine_frame_loc_ = -1;
    bool has_damage_flash_shader_ = false;
    Shader tree_composite_shader_ = {};
    bool has_tree_composite_shader_ = false;
    Shader tree_composite_no_reveal_shader_ = {};
    bool has_tree_composite_no_reveal_shader_ = false;
    Shader tree_wind_shader_ = {};
    bool has_tree_wind_shader_ = false;
    int occluder_reveal_count_loc_ = -1;
    int occluder_reveal_data_loc_ = -1;
    int occluder_reveal_screen_height_loc_ = -1;
    int occluder_reveal_inside_alpha_loc_ = -1;
    int occluder_reveal_source_rect_loc_ = -1;
    int water_gradient_screen_height_loc_ = -1;
    int water_gradient_start_loc_ = -1;
    int water_gradient_end_loc_ = -1;
    int zone_post_process_screen_height_loc_ = -1;
    int zone_post_process_camera_target_loc_ = -1;
    int zone_post_process_camera_offset_loc_ = -1;
    int zone_post_process_camera_zoom_loc_ = -1;
    int zone_post_process_zone_center_loc_ = -1;
    int zone_post_process_zone_radius_loc_ = -1;
    int zone_fill_overlay_screen_height_loc_ = -1;
    int zone_fill_overlay_camera_target_loc_ = -1;
    int zone_fill_overlay_camera_offset_loc_ = -1;
    int zone_fill_overlay_camera_zoom_loc_ = -1;
    int zone_fill_overlay_zone_center_loc_ = -1;
    int zone_fill_overlay_zone_radius_loc_ = -1;
    int zone_fill_overlay_zone_fill_rect_loc_ = -1;
    int zone_border_overlay_screen_height_loc_ = -1;
    int zone_border_overlay_camera_target_loc_ = -1;
    int zone_border_overlay_camera_offset_loc_ = -1;
    int zone_border_overlay_camera_zoom_loc_ = -1;
    int zone_border_overlay_zone_center_loc_ = -1;
    int zone_border_overlay_zone_radius_loc_ = -1;
    int map_bounds_fade_screen_height_loc_ = -1;
    int map_bounds_fade_camera_target_loc_ = -1;
    int map_bounds_fade_camera_offset_loc_ = -1;
    int map_bounds_fade_camera_zoom_loc_ = -1;
    int map_bounds_fade_fade_rect_min_loc_ = -1;
    int map_bounds_fade_fade_rect_max_loc_ = -1;
    int influence_zone_overlay_screen_height_loc_ = -1;
    int influence_zone_overlay_camera_target_loc_ = -1;
    int influence_zone_overlay_camera_offset_loc_ = -1;
    int influence_zone_overlay_camera_zoom_loc_ = -1;
    int influence_zone_overlay_map_size_world_loc_ = -1;
    int influence_zone_overlay_signed_distance_range_loc_ = -1;
    int influence_zone_overlay_tint_loc_ = -1;
    int influence_zone_overlay_pattern_phase_loc_ = -1;
    int influence_zone_overlay_pattern_frame_loc_ = -1;
    int influence_zone_overlay_to_distance_texture_loc_ = -1;
    int influence_zone_overlay_blend_t_loc_ = -1;
    int damage_flash_amount_loc_ = -1;
    int tree_composite_trunk_texture_loc_ = -1;
    int tree_composite_canopy_foreground_texture_loc_ = -1;
    int tree_composite_mask_texture_loc_ = -1;
    int tree_composite_canopy_background_rect_loc_ = -1;
    int tree_composite_trunk_rect_loc_ = -1;
    int tree_composite_canopy_foreground_rect_loc_ = -1;
    int tree_composite_mask_rect_loc_ = -1;
    int tree_composite_time_loc_ = -1;
    int tree_composite_sway_strength_loc_ = -1;
    int tree_composite_sway_speed_loc_ = -1;
    int tree_composite_phase_offset_loc_ = -1;
    int tree_composite_gradient_start_loc_ = -1;
    int tree_composite_screen_height_loc_ = -1;
    int tree_composite_inside_alpha_loc_ = -1;
    int tree_composite_reveal_count_loc_ = -1;
    int tree_composite_reveal_data_loc_ = -1;
    int tree_composite_no_reveal_trunk_texture_loc_ = -1;
    int tree_composite_no_reveal_canopy_foreground_texture_loc_ = -1;
    int tree_composite_no_reveal_mask_texture_loc_ = -1;
    int tree_composite_no_reveal_canopy_background_rect_loc_ = -1;
    int tree_composite_no_reveal_trunk_rect_loc_ = -1;
    int tree_composite_no_reveal_canopy_foreground_rect_loc_ = -1;
    int tree_composite_no_reveal_mask_rect_loc_ = -1;
    int tree_composite_no_reveal_time_loc_ = -1;
    int tree_composite_no_reveal_sway_strength_loc_ = -1;
    int tree_composite_no_reveal_sway_speed_loc_ = -1;
    int tree_composite_no_reveal_phase_offset_loc_ = -1;
    int tree_composite_no_reveal_gradient_start_loc_ = -1;
    int tree_wind_frame_rect_loc_ = -1;
    int tree_wind_time_loc_ = -1;
    int tree_wind_sway_strength_loc_ = -1;
    int tree_wind_sway_speed_loc_ = -1;
    int tree_wind_screen_height_loc_ = -1;
    int tree_wind_camera_target_loc_ = -1;
    int tree_wind_camera_offset_loc_ = -1;
    int tree_wind_camera_zoom_loc_ = -1;
    int tree_wind_gradient_start_loc_ = -1;
    float camera_shake_time_remaining_ = 0.0f;
    Texture2D influence_zone_distance_red_from_texture_ = {};
    Texture2D influence_zone_distance_blue_from_texture_ = {};
    Texture2D influence_zone_distance_red_to_texture_ = {};
    Texture2D influence_zone_distance_blue_to_texture_ = {};
    bool has_influence_zone_distance_red_from_texture_ = false;
    bool has_influence_zone_distance_blue_from_texture_ = false;
    bool has_influence_zone_distance_red_to_texture_ = false;
    bool has_influence_zone_distance_blue_to_texture_ = false;
    float influence_zone_transition_elapsed_seconds_ = Constants::kInfluenceZoneTransitionSeconds;
    uint64_t influence_zone_signature_ = 0;
    bool has_influence_zone_signature_ = false;
    std::unordered_map<int, float> fire_storm_dummy_lightning_seconds_remaining_;
    std::unordered_map<int, float> fire_storm_dummy_lightning_cooldown_seconds_remaining_;
    std::unordered_map<int, bool> fire_storm_cast_impact_played_;
    struct AltarInstance {
        int output_object_id = -1;
        GridCoord output_cell;
        std::vector<int> slot_object_ids;
        int required_slot_count = 0;
        std::vector<int> fulfilled_slot_rune_ids;
    };
    std::vector<AltarInstance> altars_;
    InfluenceDistanceField influence_zone_distance_red_from_field_;
    InfluenceDistanceField influence_zone_distance_blue_from_field_;
    InfluenceDistanceField influence_zone_distance_red_to_field_;
    InfluenceDistanceField influence_zone_distance_blue_to_field_;
    std::optional<InfluenceBuildRequest> pending_influence_build_request_;
    std::future<InfluenceBuildResult> influence_build_future_;
    bool influence_build_in_flight_ = false;
    int influence_build_generation_ = 0;

    bool audio_device_ready_ = false;
    struct EffectVolume {
        Sound sound;
        float base_volume;
    };
    std::vector<EffectVolume> effect_volumes_;
    LoadedSfx sfx_fireball_created_;
    LoadedSfx sfx_sword_swing_;
    LoadedSfx sfx_magic_wave_;
    LoadedSfx sfx_create_rune_;
    LoadedSfx sfx_volatile_cast_;
    LoadedSfx sfx_explosion_;
    LoadedSfx sfx_vase_breaking_;
    LoadedSfx sfx_ice_wall_freeze_;
    LoadedSfx sfx_ice_wall_melt_;
    LoadedSfx sfx_player_death_;
    LoadedSfx sfx_player_damaged_;
    LoadedSfx sfx_item_pickup_;
    LoadedSfx sfx_drink_potion_;
    LoadedSfx sfx_healing_field_start_;
    Music healing_field_loop_{};
    bool has_healing_field_loop_ = false;
    float healing_field_gain_ = 0.0f;
    LoadedSfx sfx_mana_crystal_start_;
    LoadedSfx sfx_mana_crystal_merge_;
    LoadedSfx sfx_mana_crystal_form_;
    LoadedSfx sfx_mana_crystal_crack_;
    LoadedSfx sfx_mana_crystal_shatter_;
    ObjectAudioLoop mana_crystal_loop_;
    std::unordered_map<int, CrystalCue> mana_crystal_cues_;
    LoadedSfx sfx_hot_earth_launch_;
    LoadedSfx sfx_hot_earth_impact_;
    ObjectAudioLoop hot_earth_loop_;
    LoadedSfx sfx_breach_formation_;
    LoadedSfx sfx_breach_launch_;
    ObjectAudioLoop breach_cruise_;
    ObjectAudioLoop breach_grind_;
    enum class BreachCue { None, Formation, Launch };
    std::unordered_map<int, BreachCue> breach_cues_;
    LoadedSfx sfx_band_unroll_;
    LoadedSfx sfx_band_impact_;
    LoadedSfx sfx_band_retract_;
    ObjectAudioLoop rolling_band_loop_;
    enum class BandCue { None, Unroll, Impact, Retract };
    std::unordered_map<int, BandCue> band_cues_;
    std::array<LoadedSfx, 3> sfx_arcane_puff_{};
    LoadedSfx sfx_fire_spirit_launch_;
    LoadedSfx sfx_fire_storm_cast_;
    LoadedSfx sfx_fire_storm_impact_;
    LoadedSfx sfx_static_upgrade_;
    LoadedSfx sfx_static_bolt_impact_;
    LoadedSfx sfx_grappling_throw_;
    LoadedSfx sfx_grappling_latch_;
    LoadedSfx sfx_earth_rune_launch_;
    LoadedSfx sfx_earth_rune_impact_;
    LoadedSfx sfx_castle_level_up_;
    LoadedSfx sfx_castle_equip_rune_;
    LoadedSfx sfx_castle_unequip_rune_;
    std::array<LoadedSfx, 3> sfx_ice_wave_cast_{};
    std::array<LoadedSfx, 3> sfx_ice_wave_impact_{};
    std::array<LoadedSfx, 2> sfx_hammer_swing_{};
    std::array<LoadedSfx, 3> sfx_hammer_impact_{};
    std::array<LoadedSfx, 3> sfx_zone_damage_{};
    std::array<LoadedSfx, 5> sfx_footstep_dirt_{};
    Music bgm_forest_day_ = {};
    bool has_bgm_forest_day_ = false;
    struct MenuTrack {
        Music stream{};
        bool loaded = false;
        bool active = false;
    };
    MenuTrack menu_ambience_, menu_theme_;
    std::optional<double> menu_theme_start_time_;
    bool bgm_forest_day_active_last_frame_ = false;
    Music fire_storm_ambient_ = {};
    bool has_fire_storm_ambient_ = false;
    float fire_storm_ambient_gain_ = 0.0f;
    Sound charging_loop_base_sound_ = {};
    bool has_charging_loop_base_sound_ = false;
    std::array<Sound, 2> charging_loop_instances_{};
    std::array<bool, 2> has_charging_loop_instances_ = {false, false};
    std::array<float, 2> charging_loop_elapsed_seconds_ = {0.0f, 0.0f};
    float charging_loop_duration_seconds_ = 0.0f;
    float charging_loop_gain_ = 0.0f;
    int charging_loop_primary_index_ = 0;
    int charging_loop_secondary_index_ = 1;
    bool charging_loop_crossfade_active_ = false;
    float charging_loop_crossfade_elapsed_seconds_ = 0.0f;
    Sound embers_loop_base_sound_ = {};
    bool has_embers_loop_base_sound_ = false;
    std::array<Sound, 2> embers_loop_instances_{};
    std::array<bool, 2> has_embers_loop_instances_ = {false, false};
    std::array<float, 2> embers_loop_elapsed_seconds_ = {0.0f, 0.0f};
    float embers_loop_duration_seconds_ = 0.0f;
    float embers_loop_gain_ = 0.0f;
    int embers_loop_primary_index_ = 0;
    int embers_loop_secondary_index_ = 1;
    bool embers_loop_crossfade_active_ = false;
    float embers_loop_crossfade_elapsed_seconds_ = 0.0f;
    Vector2 local_footstep_prev_pos_ = {0.0f, 0.0f};
    bool has_local_footstep_prev_pos_ = false;
    float local_footstep_distance_accumulator_ = 0.0f;
};
