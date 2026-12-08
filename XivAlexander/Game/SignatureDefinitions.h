#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <Windows.h>

#include "Game/AsiStream.h"
#include "Game/ComplexSignature.h"
#include "Game/Oodle.h"
#include "Game/SoundEngine.h"

namespace XivAlexander::Game {
	struct AtkValue;
}

// One signature per feature. Optional parts are logged when missing while the rest still resolves.
namespace XivAlexander::Game::Resolved {
	using SqPackIndexLookupFn = bool(*)(void* sqpackManager, const char* path, uint32_t* outOffset, uint32_t* outDatIndex);

	struct SqpackLookupHooksFunctions {
		// The two index-kind lookup functions set by LoadSqPack.
		std::vector<SqPackIndexLookupFn> IndexLookups;
	};

	using StringIndirectionResolverFn = const char8_t*(*)(const char8_t* str);
	using CutSceneLanguageGetterFn = int(*)(void* p);
	// Registers server-sent text for a "_rsv_" key.
	using AddRsvStringFn = bool(*)(void* layoutWorld, const char* key, const uint8_t* value, size_t valueLength);

	// Looks up the text registered for a "_rsv_" key.
	using ResolveRsvStringFn = const char*(*)(const char* key);
	struct RsvStringFunctions {
		AddRsvStringFn Add{};
		ResolveRsvStringFn Resolve{};
	};

	struct TextHooksFunctions {
		std::optional<CutSceneLanguageGetterFn> CutSceneLanguageGetter;
		std::vector<StringIndirectionResolverFn> StringIndirectionResolvers;
		std::optional<RsvStringFunctions> RsvStrings;
	};

	struct OpcodeGuesserCandidates {
		struct PayloadWriter {
			size_t Offset;
			uint32_t PayloadSize;
			uint16_t Opcode;
		};

		std::vector<PayloadWriter> PayloadWriters;
		std::optional<uint16_t> S2C_ActionEffects[5];
		std::optional<uint16_t> S2C_ActorControl;
		std::optional<uint16_t> S2C_ActorControlSelf;
		std::optional<uint16_t> S2C_ActorCast;
		std::optional<uint16_t> C2S_ActionRequest;
		std::optional<uint16_t> C2S_ActionRequestGroundTargeted;
	};

	struct AudioResamplerFunctions {
		uint32_t* MixRateSetup{};
		SoundVoiceRenderInfo Render;
		// Optional voice hooks. The mix rate still works without them.
		std::optional<SoundVoiceFunctions> Voice;
		std::optional<SoundBufferEndInfo> BufferEnd;
	};

	struct AltCodecMusicSupportFunctions {
		AsiStreamAttributeFn Attribute{};
		AsiStreamResetFn Reset{};
		AsiStreamOpenFn Open{};
		AsiStreamSetUpDecoderFn SetUpDecoder{};
		AsiStreamProcessFn Process{};
		uint32_t PeekBytes{};
	};

	using MessageLoopFn = bool(*)();

	struct MainThreadTimingHandlerFunctions {
		MessageLoopFn SingleMessageLoop{};
	};

	// Starts a lobby login using AgentLobby's Utf8String sessionId.
	using LobbyLoginFn = bool(*)(void* self, void* sessionId, void* arg3, void* arg4, void* arg5, void* arg6, uint8_t arg7, uint8_t arg8);
	// Handles OK on a lobby error dialog, outputting the result AtkValue.
	using LobbyErrorDialogFn = uint64_t(*)(void* self, void* arg2, AtkValue& result);

	// Session switching and expired-session detection work independently.
	struct LoginSessionsFunctions {
		std::optional<LobbyLoginFn> LobbyLogin;
		std::optional<LobbyErrorDialogFn> LobbyErrorDialog;
	};

	// Returns TextService IME mode (0 when closed).
	using ImeModeGetterFn = uint32_t(*)(void* textService);

	struct ImeModeIndicatorFunctions {
		ImeModeGetterFn GetImeMode{};
		// Game window HIMC pointer queried by GetImeMode.
		void* const* InputContext{};
	};

	struct FontReplacementFunctions {
		// Call site of Kernel::SwapChain::Present in DeviceDX11::PostTick.
		uint8_t* PresentCall{};
	};

	// Stages the blend state, texture, and texture size constant for UI draw commands.
	using AtkServerSetDrawStateFn = void(*)(void* server, void* state, uint8_t textureDivisor);

	struct SubpixelTextFunctions {
		AtkServerSetDrawStateFn SetDrawState{};
		size_t TextureWidth{};
		size_t RenderingToTexture{};
	};

	// Returns pointer to the static 0-based loaded sheet language.
	using ExcelLanguageGetterFn = const int32_t*(*)(void* excelModuleInterface);
	// Formats a noun using the sheet's handler.
	using LocalizeProcessNounFn = bool(*)(void* localize, void* sheetName, void* output);
	// Handles noun macros using Localize or plain sheet text.
	using TextModuleProcessNounFn = int32_t(*)(void* textModule, const uint8_t* macro, int32_t length, void* parameters, uint8_t hasCase, int32_t language, void* output);
	// Wraps a single text string and updates wrapper language flags.
	using TextWrapFn = int32_t(*)(void* wrapper, void* text, void* lines, void* style, uint8_t paging);

	struct DisplayLanguageNouns {
		ExcelLanguageGetterFn GetLanguage{};
		LocalizeProcessNounFn ProcessNoun{};
		uint8_t* LanguageCall{};
		size_t Interface{};
		size_t Map{};
		size_t NodeIsNil{};
		size_t NodeSize{};

		struct MacroHandler {
			TextModuleProcessNounFn Function{};
			uint8_t* LocalizeCall{};
			size_t Interface{};
		};

		std::vector<MacroHandler> MacroHandlers;
	};

	struct DisplayLanguageWrap {
		ExcelLanguageGetterFn GetLanguage{};
		TextWrapFn Wrap{};
		uint8_t* LanguageCall{};
		size_t Interface{};
		size_t KoreanFlag{};
		size_t ModuleWrapper{};
		size_t ModuleFonts{};
		size_t WrapperFonts{};
	};

	// Two-byte branch instruction replaced by a short jump to either branch.
	struct LanguageBranchPatch {
		uint8_t* Instruction{};
		uint16_t Original{};
		uint16_t JumpToFirst{};
		uint16_t JumpToSecond{};
	};

	struct DisplayLanguageFunctions {
		std::optional<DisplayLanguageNouns> Nouns;
		std::optional<DisplayLanguageWrap> Wrap;
		// AddonTalk::OnRefresh line-count branch (4 fixed vs 3 ULD lines).
		std::optional<LanguageBranchPatch> TalkLines;
		// AddonTalkSubtitle scale branch (enlarged vs normal).
		std::optional<LanguageBranchPatch> SubtitleScale;
	};

	// Formats outgoing or logged chat input through PronounModule.
	using ProcessShellCommandMessageFn = void*(*)(void* pronounModule, void* input, uint8_t flag);

	struct OutgoingTextFunctions {
		ProcessShellCommandMessageFn ProcessShellCommandMessage{};
	};

	[[nodiscard]] std::string to_string(const OutgoingTextFunctions& value);

	[[nodiscard]] std::string to_string(const DisplayLanguageNouns::MacroHandler& value);
	[[nodiscard]] std::string to_string(const DisplayLanguageNouns& value);
	[[nodiscard]] std::string to_string(const DisplayLanguageWrap& value);
	[[nodiscard]] std::string to_string(const LanguageBranchPatch& value);
	[[nodiscard]] std::string to_string(const DisplayLanguageFunctions& value);

	[[nodiscard]] std::string to_string(const SqpackLookupHooksFunctions& value);
	[[nodiscard]] std::string to_string(const RsvStringFunctions& value);
	[[nodiscard]] std::string to_string(const TextHooksFunctions& value);
	[[nodiscard]] std::string to_string(const OpcodeGuesserCandidates& value);
	[[nodiscard]] std::string to_string(const AudioResamplerFunctions& value);
	[[nodiscard]] std::string to_string(const AltCodecMusicSupportFunctions& value);
	[[nodiscard]] std::string to_string(const MainThreadTimingHandlerFunctions& value);
	[[nodiscard]] std::string to_string(const LoginSessionsFunctions& value);
	[[nodiscard]] std::string to_string(const ImeModeIndicatorFunctions& value);
	[[nodiscard]] std::string to_string(const FontReplacementFunctions& value);
	[[nodiscard]] std::string to_string(const SubpixelTextFunctions& value);

	extern const Signatures::ComplexSignature<SqpackLookupHooksFunctions> SqpackLookupHooks;
	extern const Signatures::ComplexSignature<TextHooksFunctions> TextHooks;
	extern const Signatures::ComplexSignature<Oodle::OodleNetworkFunctions> OodleNetwork;
	extern const Signatures::ComplexSignature<OpcodeGuesserCandidates> OpcodeGuesser;
	extern const Signatures::ComplexSignature<AudioResamplerFunctions> AudioResampler;
	extern const Signatures::ComplexSignature<AltCodecMusicSupportFunctions> AltCodecMusicSupport;
	extern const Signatures::ComplexSignature<MainThreadTimingHandlerFunctions> MainThreadTimingHandler;
	extern const Signatures::ComplexSignature<LoginSessionsFunctions> LoginSessions;
	extern const Signatures::ComplexSignature<ImeModeIndicatorFunctions> ImeModeIndicator;
	extern const Signatures::ComplexSignature<FontReplacementFunctions> FontReplacement;
	extern const Signatures::ComplexSignature<SubpixelTextFunctions> SubpixelText;
	extern const Signatures::ComplexSignature<DisplayLanguageFunctions> DisplayLanguage;
	extern const Signatures::ComplexSignature<OutgoingTextFunctions> OutgoingText;
}

// Each CrowdFix fix resolves independently.
namespace XivAlexander::Game::Resolved::CrowdFix {
	using TaskManagerExecuteAllTasksFn = void(*)(void* taskManager, float* deltaTime);
	using JobPoolWakeAllFn = void(*)(void* jobPool);
	using JobListKickFn = uint32_t(*)(void* taskManager, void* jobList);
	using ParallelForHelpFn = void(*)(void* group);
	using NotifierLinkFn = void(*)(void* notifier);
	using SkeletonPoseSyncWalkFn = void(*)(void* skeletonList);
	using GraphicsAllocatorFreeFn = void(*)(void* allocator, void* block);
	using CompanionFollowFn = void(*)(void* companion);
	using AnimationUpdateFn = void(*)(void* skeletons, float deltaTime);
	using AnimationTailFn = void(*)(void* skeleton, float deltaTime);
	using AnimationTailAppendFn = void(*)(void* submitBase, void* skeleton);
	using CameraCullJobFn = int64_t(*)(void* cullingManager, uint8_t* item);
	using GroundRayActiveFn = bool(*)(const void* ground);
	using CommandListGatherFn = uint64_t(*)(void* device, uint32_t list, uint8_t** cursor, uint32_t* remaining, uint8_t** results, uint32_t* counts, uint32_t* total);
	using CommandListSortFn = void(*)(uint8_t* out, uint8_t* in, int32_t first, int32_t last);

	// Predicate kind tested by a Kernel::Notifier callback before processing.
	enum class NotifierWorkTest {
		BufferFlags,
		IndexBufferFlags,
		TextureMappedFlags,
		TextureMappedOrUploadFlags,
		ConstantBufferFlags,
	};

	struct JobPoolLayout {
		size_t TaskManagerJobPool{};
		size_t Threads{};
		size_t ThreadCount{};
		size_t ThreadSkip{};
		size_t ThreadWakeCount{};
		size_t ThreadEvent{};
		int32_t ThreadWakeLimit{};
	};

	struct JobRunLayout {
		size_t ThreadPool{};
		size_t PoolContext{};
		size_t TaskRunSlot{};
		size_t TaskRunWithArgumentSlot{};
	};

	struct ParallelForGroupLayout {
		size_t Writers{};
		size_t WriterCount{};
		size_t JobList{};
		size_t JobContext{};
		size_t Job{};
		size_t Chunks{};
		size_t BlocksClaimed{};
		size_t ClaimCounters[2]{};
		size_t PerItemClaims{};
		size_t WriterSize{};
		size_t WriterItems{};
		size_t WriterBlock{};
		size_t ChunkCount{};
		size_t ChunkBlocks{};
		size_t BlockItems{};
		size_t JobListWaitSlot{};
	};

	struct GraphicsAllocatorLayout {
		size_t Lock{};
		size_t ChunkTable{};
		size_t ChunkCount{};
		size_t ChunkStride{};
		size_t ChunkBase{};
		size_t ChunkSpan{};
		uint64_t PageMask{};
		size_t PageIndex{};
		size_t Backing{};
		size_t BackingFreeSlot{};
	};

	struct PartialSkeletonLayout {
		size_t Count{};
		size_t Array{};
		size_t Stride{};
		size_t Pose{};
	};

	struct CommandListLayout {
		size_t ContextArray{};
		size_t ContextCount{};
		size_t ContextSize{};
		size_t Lists{};
		size_t ListSize{};
		size_t ListFirstBlock{};
		size_t ListFreeSlots{};
		size_t ListBlocks{};
		size_t BlockSize{};
		size_t NextBlock{};
		size_t EntrySize{};
	};

	struct NotifierCallbackTest {
		const void* Function{};
		NotifierWorkTest Test{};
		ptrdiff_t FlagsOffset{};
		uint32_t Mask{};
		uint32_t SecondMask{};
	};

	// Hook target driving per-frame CrowdFix updates.
	struct FixDriverFunctions {
		TaskManagerExecuteAllTasksFn ExecuteAllTasks{};
	};

	// Kernel::Notifier list and pre-present / post-kick loops.
	struct SkipIdleNotifiersFunctions {
		CRITICAL_SECTION* Lock{};
		void* const* Head{};
		size_t NextOffset{};
		size_t PrePresentSlot{};
		size_t PostKickSlot{};
		NotifierLinkFn Link{};
		NotifierLinkFn Unlink{};
		uint8_t* PrePresentLoop{};
		size_t PrePresentLoopLength{};
		uint8_t* PostKickLoop{};
		size_t PostKickLoopLength{};
		std::vector<NotifierCallbackTest> CallbackTests;
	};

	struct ChainWorkerWakeupsFunctions {
		const uint32_t* QueueIndices{};
		JobPoolWakeAllFn WakeAll{};
		JobPoolLayout Layout;
	};

	struct DedupeSkeletonSyncsFunctions {
		SkeletonPoseSyncWalkFn SyncWalk{};
	};

	struct TrimCullingClearFunctions {
		uint32_t* ClearCount{};
		uint32_t FullCount{};
		size_t ObjectMask{};
		uint32_t ObjectMaskWords{};
		void* const* CullingManager{};
	};

	struct ShortenAllocatorLockFunctions {
		GraphicsAllocatorFreeFn Free{};
		GraphicsAllocatorLayout Layout;
	};

	struct PoolStagingBlocksFunctions {
		void* const* AllocatorManager{};
		size_t AllocatorOffset{};
		const void* const* Vtable{};
		size_t TerminateSlot{};
		size_t AllocSlot{};
		size_t FreeSlot{};
		size_t SizeSlot{};
		size_t AllocCounter{};
	};

	struct FreezeHiddenMinionsFunctions {
		CompanionFollowFn Follow{};
		size_t RenderFlagsOffset{};
	};

	struct SkipPrepareWaitFunctions {
		uint8_t* ArrayList{};
		uint8_t* SingleItemList{};
	};

	struct InlineBgPrepFunctions {
		JobListKickFn Kick{};
		void* const* RenderManager{};
		size_t PrepListOffset{};
		size_t ListCountSlot{};
		size_t ListPrepareSlot{};
		size_t ListDescribeSlot{};
		JobPoolLayout Pool;
		JobRunLayout Run;
	};

	struct SkipHiddenHotbarsFunctions {
		uint8_t* Bar{};
		uint8_t* CrossBar{};
		size_t Length{};
	};

	struct ParallelAnimTailFunctions {
		AnimationUpdateFn Update{};
		AnimationTailFn Tail{};
		int32_t* EntryCount{};
		void* Entries{};
		void* const* SubmitBase{};
		size_t GroupOffset{};
		ParallelForGroupLayout Group;
		void* const* TaskManager{};
		JobListKickFn Kick{};
		ParallelForHelpFn HelpPerItem{};
		ParallelForHelpFn HelpBlocks{};
		AnimationTailAppendFn Append{};
		PartialSkeletonLayout Partials;
		size_t SkeletonGround{};
		GroundRayActiveFn GroundRayActive{};
		size_t PartialPendingRemovals{};
	};

	struct SplitCharacterCullingFunctions {
		CameraCullJobFn CullJob{};
		uint8_t CharacterItemType{};
		size_t ItemSize{};
		size_t StartOffset{};
		size_t CountOffset{};
	};

	struct PerItemCullingClaimsFunctions {
		void* const* CullingManager{};
		size_t CellGroupOffset{};
		ParallelForHelpFn CellHelpPerItem{};
		ParallelForHelpFn CellHelpBlocks{};
		size_t SetupGroupOffset{};
		ParallelForHelpFn SetupHelpPerItem{};
		ParallelForHelpFn SetupHelpBlocks{};
	};

	struct GatherUsedCommandsFunctions {
		CommandListGatherFn Gather{};
		CommandListSortFn Sort{};
		CommandListLayout Layout;
	};

	[[nodiscard]] std::string to_string(const PartialSkeletonLayout& value);
	[[nodiscard]] std::string to_string(const ParallelForGroupLayout& value);
	[[nodiscard]] std::string to_string(const FixDriverFunctions& value);
	[[nodiscard]] std::string to_string(const SkipIdleNotifiersFunctions& value);
	[[nodiscard]] std::string to_string(const ChainWorkerWakeupsFunctions& value);
	[[nodiscard]] std::string to_string(const DedupeSkeletonSyncsFunctions& value);
	[[nodiscard]] std::string to_string(const TrimCullingClearFunctions& value);
	[[nodiscard]] std::string to_string(const ShortenAllocatorLockFunctions& value);
	[[nodiscard]] std::string to_string(const PoolStagingBlocksFunctions& value);
	[[nodiscard]] std::string to_string(const FreezeHiddenMinionsFunctions& value);
	[[nodiscard]] std::string to_string(const SkipPrepareWaitFunctions& value);
	[[nodiscard]] std::string to_string(const InlineBgPrepFunctions& value);
	[[nodiscard]] std::string to_string(const SkipHiddenHotbarsFunctions& value);
	[[nodiscard]] std::string to_string(const ParallelAnimTailFunctions& value);
	[[nodiscard]] std::string to_string(const SplitCharacterCullingFunctions& value);
	[[nodiscard]] std::string to_string(const PerItemCullingClaimsFunctions& value);
	[[nodiscard]] std::string to_string(const GatherUsedCommandsFunctions& value);

	extern const Signatures::ComplexSignature<FixDriverFunctions> FixDriver;
	extern const Signatures::ComplexSignature<SkipIdleNotifiersFunctions> SkipIdleNotifiers;
	extern const Signatures::ComplexSignature<ChainWorkerWakeupsFunctions> ChainWorkerWakeups;
	extern const Signatures::ComplexSignature<DedupeSkeletonSyncsFunctions> DedupeSkeletonSyncs;
	extern const Signatures::ComplexSignature<TrimCullingClearFunctions> TrimCullingClear;
	extern const Signatures::ComplexSignature<ShortenAllocatorLockFunctions> ShortenAllocatorLock;
	extern const Signatures::ComplexSignature<PoolStagingBlocksFunctions> PoolStagingBlocks;
	extern const Signatures::ComplexSignature<FreezeHiddenMinionsFunctions> FreezeHiddenMinions;
	extern const Signatures::ComplexSignature<SkipPrepareWaitFunctions> SkipPrepareWait;
	extern const Signatures::ComplexSignature<InlineBgPrepFunctions> InlineBgPrep;
	extern const Signatures::ComplexSignature<SkipHiddenHotbarsFunctions> SkipHiddenHotbars;
	extern const Signatures::ComplexSignature<ParallelAnimTailFunctions> ParallelAnimTail;
	extern const Signatures::ComplexSignature<SplitCharacterCullingFunctions> SplitCharacterCulling;
	extern const Signatures::ComplexSignature<PerItemCullingClaimsFunctions> PerItemCullingClaims;
	extern const Signatures::ComplexSignature<GatherUsedCommandsFunctions> GatherUsedCommands;
}

// Layouts and function pointers resolved for font replacement.
namespace XivAlexander::Game::Resolved::Fonts {
	struct StageLayout {
		void* const* Instance{};
		int32_t FontManager{};
	};

	struct FontManagerLayout {
		int32_t Fonts{};
		int32_t FontCount{};
		int32_t FontSetCount{};
		int32_t FontSetSize{};
		int32_t FontSize{};
	};

	struct FontSetLayout {
		void* PickFont{};
		int32_t ScaledSizeY{};
		int32_t NodeScaleX{};
		int32_t NodeScaleY{};
		int32_t CurrentFont{};
		int32_t CurrentFontSize{};
		std::optional<int32_t> DrawFlags;
	};

	struct FontLayout {
		void* GetGlyph{};
		void* LayOutCharacter{};
		void* BuildFont{};
		void* UnloadFont{};
		int32_t MaxTextures{};
		int32_t Textures{};
		int32_t KerningCount{};
		int32_t TextureWidth{};
		int32_t Size{};
		int32_t Ascent{};
		int32_t GlyphMap{};
		int32_t Secondary{};
		int32_t SecondaryRatio{};
		int32_t TextureCount{};
		int32_t Flags{};
		std::optional<int32_t> XShift;
	};

	struct UiLayout {
		int32_t StageUnitManager{};
		int32_t LoadedUnitsCount{};
		int32_t LoadedUnitsEntries{};
		int32_t UnitUld{};
		int32_t UldNodeList{};
		int32_t UldNodeListCount{};
		int32_t NodeType{};
		int32_t ComponentNodeComponent{};
		int32_t ComponentUld{};
	};

	struct ResourceHandleLayout {
		int32_t FileName{};
		int32_t FileNameLength{};
		int32_t FileNameCapacity{};
	};

	struct TextureFunctions {
		void* const* Device{};
		void* CreateTexture2D{};
		int32_t D3D11Texture2D{};
	};

	struct ReplacerFunctions {
		void* BuildFontCache{};
		void* FreeFontCache{};
		void* const* RendererVtable{};
		void* const* RenderCountVtable{};
		int32_t FontCacheSlot{};
		int32_t FontCacheFlags{};
		std::optional<int32_t> StateFlags;
	};

	struct FontTablesLayout {
		void* Game{};
		void* LobbyA{};
		void* LobbyB{};
		int32_t Count{};
		int32_t EntrySize{};
		int32_t FdtName{};
	};

	struct NamePlateFunctions {
		void* AllocateBake{};
		void* BakePrepare{};
		void* DrawBaked{};
		int32_t AddonBakePlate{};
		int32_t AddonObjects{};
		int32_t ObjectSize{};
		int32_t ObjectCount{};
		int32_t ObjectNameText{};
		int32_t ObjectTextW{};
		int32_t ObjectTextH{};
		int32_t ObjectNeedsToBeBaked{};
		int32_t BakeTextYOffset{};
		int32_t BakeAlpha{};
		int32_t RendererCurrentBakeData{};
		int32_t NodeTransform{};
		int32_t NodeWidth{};
		int32_t NodeHeight{};
		int32_t NodeParent{};
		int32_t NodeScaleX{};
		// Null if not found, leaving live mode unavailable.
		void* Draw{};
		int32_t RendererFixedFontResolution{};
	};

	struct ShaderTablesLayout {
		void* BindFontShaders{};
		int32_t ShaderCount{};
		int32_t PixelShaderFiles{};
		int32_t PixelShaders{};
		int32_t D3DShader{};
	};

	struct EdgeShaderFunctions {
		int32_t ModuleServer{};
		int32_t ModuleFontManager{};
	};

	struct LineBreakerFunctions {
		void* SplitWord{};
		void* FitUnits{};
		int32_t ConsumedUnits{};
		int32_t MaxUnits{};
		int32_t UsedUnits{};
	};

	struct MeasureFunctions {
		void* SetUp{};
		int32_t NodeTextFlags{};
		uint8_t NodeBoldFlag{};
		int32_t NodeTransform{};
		int32_t SetUnscaledSizeY{};
		int32_t SetPickScale{};
		void* TextWrapLayout{};
	};

	[[nodiscard]] std::string to_string(const StageLayout& value);
	[[nodiscard]] std::string to_string(const FontManagerLayout& value);
	[[nodiscard]] std::string to_string(const FontSetLayout& value);
	[[nodiscard]] std::string to_string(const FontLayout& value);
	[[nodiscard]] std::string to_string(const UiLayout& value);
	[[nodiscard]] std::string to_string(const ResourceHandleLayout& value);
	[[nodiscard]] std::string to_string(const TextureFunctions& value);
	[[nodiscard]] std::string to_string(const ReplacerFunctions& value);
	[[nodiscard]] std::string to_string(const FontTablesLayout& value);
	[[nodiscard]] std::string to_string(const NamePlateFunctions& value);
	[[nodiscard]] std::string to_string(const ShaderTablesLayout& value);
	[[nodiscard]] std::string to_string(const EdgeShaderFunctions& value);
	[[nodiscard]] std::string to_string(const LineBreakerFunctions& value);
	[[nodiscard]] std::string to_string(const MeasureFunctions& value);

	extern const Signatures::ComplexSignature<StageLayout> Stage;
	extern const Signatures::ComplexSignature<FontManagerLayout> FontManager;
	extern const Signatures::ComplexSignature<FontSetLayout> FontSet;
	extern const Signatures::ComplexSignature<FontLayout> Font;
	extern const Signatures::ComplexSignature<UiLayout> Ui;
	extern const Signatures::ComplexSignature<ResourceHandleLayout> ResourceHandles;
	extern const Signatures::ComplexSignature<TextureFunctions> Textures;
	extern const Signatures::ComplexSignature<ReplacerFunctions> Replacer;
	extern const Signatures::ComplexSignature<FontTablesLayout> FontTables;
	extern const Signatures::ComplexSignature<NamePlateFunctions> NamePlates;
	extern const Signatures::ComplexSignature<ShaderTablesLayout> ShaderTables;
	extern const Signatures::ComplexSignature<EdgeShaderFunctions> EdgeShader;
	extern const Signatures::ComplexSignature<LineBreakerFunctions> LineBreaker;
	extern const Signatures::ComplexSignature<MeasureFunctions> Measure;
}
