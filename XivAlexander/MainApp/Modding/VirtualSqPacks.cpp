#include "pch.h"
#include "MainApp/Modding/VirtualSqPacks.h"

#include "MainApp/Modding/ExcelMerger.h"
#include "MainApp/Modding/FutureReservations.h"
#include "MainApp/Modding/GamePause.h"
#include "MainApp/Modding/SqpackRebuildLock.h"
#include "MainApp/Modding/StreamTags.h"
#include "MainApp/Modding/PackQueue.h"
#include "MainApp/Modding/PackSources.h"
#include "MainApp/Modding/TtmpLibrary.h"

#include <xivres/ex_skeleton_table.h>
#include <xivres/equipment_deformer_parameter.h>
#include <xivres/equipment_and_gimmick_parameter.h>
#include <xivres/image_change_data.h>
#include <xivres/packed_stream.standard.h>
#include <xivres/sqpack.generator.h>
#include <xivres/packed_stream.h>
#include <xivres/unpacked_stream.h>
#include <xivres/textools.h>

#include "MainApp/Windows/ProgressPopupWindow.h"
#include "MainApp/App.h"
#include "Config.h"
#include "Misc/Logger.h"
#include "resource.h"
#include "Utils/StringUtils.h"
#include "XivAlexander.h"

struct XivAlexander::Apps::MainApp::Features::Modding::VirtualSqPacks::Implementation {
	App& App;
	VirtualSqPacks& Sqpacks;
	const std::shared_ptr<Config> Config;
	const std::shared_ptr<Misc::Logger> Logger;
	const std::filesystem::path SqpackPath;

	static constexpr int PathTypeIndex = -1;
	static constexpr int PathTypeIndex2 = -2;
	static constexpr int PathTypeInvalid = -3;

	static constexpr size_t BuilderCount = 4;

	SqpackRebuildLock& RebuildLock;
	PackQueue Queue;
	PackSources Sources;
	TtmpLibrary Library;
	TtmpLibrary::Reservations PackReservations;
	FutureReservations Reservations;
	std::map<const Pack*, std::vector<xivres::path_spec>> AppliedReplacementFiles;

	std::shared_ptr<xivres::sqpack::generator::sqpack_view_entry_cache> DataViewBuffer;
	std::shared_ptr<const xivres::stream> EmptyScd;

	xivres::util::on_dtor::multi Cleanup;

	Implementation(MainApp::App& app, VirtualSqPacks* sqpacks, std::filesystem::path sqpackPath, SqpackRebuildLock& ioGate, HANDLE hCancelEvent)
		: App(app)
		, Sqpacks(*sqpacks)
		, Config(Config::Acquire())
		, Logger(Misc::Logger::Acquire())
		, SqpackPath(std::move(sqpackPath))
		, RebuildLock(ioGate)
		, Queue(SqpackPath)
		, Library(SqpackPath) {
		const auto actCtx = Dll::ActivationContext().With();
		{
			Window::ProgressPopupWindow progressWindow(Dll::FindGameMainWindow(false));
			progressWindow.Show(std::chrono::milliseconds(5000));
			progressWindow.UpdateMessage(xivres::util::unicode::convert<std::string>(Config->Runtime.GetStringRes(IDS_TITLE_DISCOVERINGFILES)));

			HANDLE hCancelWait = nullptr;
			if (hCancelEvent && !RegisterWaitForSingleObject(&hCancelWait, hCancelEvent, [](void* hProgressCancelEvent, BOOLEAN) {
				SetEvent(static_cast<HANDLE>(hProgressCancelEvent));
			}, static_cast<HANDLE>(progressWindow.GetCancelEvent()), INFINITE, WT_EXECUTEONLYONCE))
				throw Utils::Win32::Error("RegisterWaitForSingleObject");
			const auto unregisterCancelWait = xivres::util::on_dtor([hCancelWait] {
				if (hCancelWait)
					UnregisterWaitEx(hCancelWait, INVALID_HANDLE_VALUE);
			});

			Queue.Discover(progressWindow);
			Library.Scan(progressWindow);

			PackReservations = Library.CollectReservations(progressWindow);

			if (progressWindow.GetCancelEvent().Wait(0) != WAIT_OBJECT_0)
				Sources.SetExcelEntries(ExcelMerger::SetUp(SqpackPath, progressWindow));
		}

		DataViewBuffer = std::make_shared<xivres::sqpack::generator::sqpack_view_entry_cache>();
		Cleanup += DataViewBuffer->OnStreamWindowPredicted([this](const xivres::path_spec& pathSpec, std::optional<std::chrono::steady_clock::duration> interval) {
			if (interval) {
				Logger->Format<LogLevel::Info>(LogCategory::VirtualSqPacks,
					"{}: estimating next read in {:.2f}s", pathSpec, std::chrono::duration<double>(*interval).count());
			} else {
				Logger->Format<LogLevel::Info>(LogCategory::VirtualSqPacks,
					"{}: no next read estimation available", pathSpec);
			}
		});
		Queue.Start(BuilderCount,
			[this](Pack& pack) { BuildPack(pack); },
			[this](Pack& pack) { ApplyToPacks({&pack}, false); });

		Cleanup += Config->Runtime.Modding.MuteVoice.Battle.OnChange([this] { ReflectUsedEntries(); });
		Cleanup += Config->Runtime.Modding.MuteVoice.Cm.OnChange([this] { ReflectUsedEntries(); });
		Cleanup += Config->Runtime.Modding.MuteVoice.Emote.OnChange([this] { ReflectUsedEntries(); });
		Cleanup += Config->Runtime.Modding.MuteVoice.Line.OnChange([this] { ReflectUsedEntries(); });
		Cleanup += Config->Runtime.Modding.Ttmp.ChoicesFiles.OnChange([this] {
			{
				const auto lock = Queue.Lock();
				Library.ReloadChoices();
			}
			ReflectUsedEntries();
		});
		Cleanup += Config->Runtime.Modding.GameResourceFileEntryRootDirectories.OnChange([this] {
			Sources.RescanReplacementRoots();
			ReflectUsedEntries();
		});
	}

	~Implementation() {
		Queue.Stop();
		Cleanup.clear();
	}

	void BuildPack(Pack& pack) {
		auto& creator = *pack.Creator;
		if (auto emptyScd = Sources.Populate(creator, pack.IndexPath, PackReservations, Reservations))
			EmptyScd = std::move(emptyScd);

		pack.Views.emplace(creator.export_to_views(false, DataViewBuffer, creator.DatName.starts_with("0c")));
		pack.Creator.reset();
	}

	std::shared_ptr<xivres::stream> GetOriginalEntry(const xivres::path_spec& pathSpec) const {
		const auto pack = Queue.Find(pathSpec);
		const auto views = pack ? Queue.EnsureBuilt(*pack) : nullptr;
		if (!views)
			throw std::out_of_range("entry not found");

		const auto replacements = Sources.GetReplacementFiles(pack->Key, pack->IndexPath);
		if (const auto it = replacements->find(pathSpec); it != replacements->end())
			return std::make_shared<xivres::unpacked_stream>(it->second.Stream);

		const auto entry = views->find_entry(pathSpec);
		if (!entry || !entry->base_stream() || entry->base_stream()->get_packed_type() == xivres::packed::type::placeholder)
			throw std::out_of_range("entry not found");

		return std::make_shared<xivres::unpacked_stream>(entry->base_stream());
	}

	struct ApplyTempData {
		std::map<xivres::path_spec, std::tuple<xivres::sqpack::generator::entry_info*, std::shared_ptr<const xivres::packed_stream>, std::string>, xivres::path_spec::AllHashComparator> Replacements;
		std::map<std::string, xivres::ex_skeleton_table_file> Est;
		std::optional<xivres::equipment_and_gimmick_parameter_file> Eqp;
		std::optional<xivres::equipment_and_gimmick_parameter_file> Gmp;
		std::map<std::string, xivres::image_change_data::file> Imc;
		std::map<std::pair<xivres::textools::metafile::item_types, uint32_t>, xivres::equipment_deformer_parameter_file> Eqdp;
		FutureReservations::Streams Unplaced;
	};

	void ReflectUsedEntries() {
		const auto pause = GamePause(App);
		const auto resumeIo = RebuildLock.Hold();

		const auto lock = PackQueue::ApplyLock(Queue);
		ApplyToPacks(Queue.Built(), true);

		if (DataViewBuffer)
			DataViewBuffer->flush();

		Sqpacks.OnTtmpSetsChanged();
	}

	// Stops reads and builders so moved files stay closed, then reapplies all packs.
	void ChangeTtmpLayout(const std::function<void(bool& changed)>& change) {
		auto changed = false;
		std::exception_ptr error;
		{
			const auto pause = GamePause(App);
			const auto resumeIo = RebuildLock.Hold();
			const auto lock = PackQueue::ApplyLock(Queue);
			try {
				change(changed);
			} catch (...) {
				error = std::current_exception();
			}

			if (changed) {
				ApplyToPacks(Queue.Built(), true);
				if (DataViewBuffer)
					DataViewBuffer->flush();
			}
		}

		if (changed)
			Sqpacks.OnTtmpSetsChanged();
		if (error)
			std::rethrow_exception(error);
	}

	void ApplyToPacks(const std::set<const Pack*>& packs, bool reconcileTtmpFiles) {
		const auto lock = PackQueue::ApplyLock(Queue);
		ApplyTempData tempData;

		const auto packOf = [this, &packs](const xivres::path_spec& pathSpec) -> const Pack* {
			const auto pack = Queue.Find(pathSpec);
			return pack && packs.contains(pack) ? pack : nullptr;
		};

		for (const auto pack : packs) {
			if (!pack->Views)
				continue;
			const auto& view = *pack->Views;

			auto& applied = AppliedReplacementFiles[pack];
			for (const auto& pathSpec : applied)
				FindPlaceholders(view, tempData, pathSpec);
			applied.clear();

			const auto replacementFiles = Sources.GetReplacementFiles(pack->Key, pack->IndexPath);
			for (const auto& [pathSpec, file] : *replacementFiles) {
				applied.emplace_back(pathSpec);
				FindPlaceholders(view, tempData, pathSpec);
				if (const auto it = tempData.Replacements.find(pathSpec); it != tempData.Replacements.end()) {
					std::get<1>(it->second) = file.Stream;
					std::get<2>(it->second) = std::format("Replacement file {}", Utils::ToUtf8(file.File));
				} else {
					tempData.Unplaced.insert_or_assign(pathSpec, file.Stream);
				}
			}
		}

		if (const auto soundPack = Queue.Find(SqpackPath / L"ffxiv/070000.win32.index2"); EmptyScd && soundPack && packs.contains(soundPack) && soundPack->Views) {
			const auto& voice = PackSources::VoiceDirectories();
			for (const auto& entry : soundPack->Views->Entries) {
				const auto provider = entry;
				const auto& pathSpec = provider->path_spec();
				if (std::ranges::find(voice.All, pathSpec.path_hash()) != voice.All.end())
					tempData.Replacements.try_emplace(pathSpec, provider, std::shared_ptr<xivres::packed_stream>(), std::string());

				if ((pathSpec.path_hash() == voice.Battle && Config->Runtime.Modding.MuteVoice.Battle)
					|| (pathSpec.path_hash() == voice.Cm && Config->Runtime.Modding.MuteVoice.Cm)
					|| (pathSpec.path_hash() == voice.Emote && Config->Runtime.Modding.MuteVoice.Emote)
					|| (pathSpec.path_hash() == voice.Line && Config->Runtime.Modding.MuteVoice.Line))
					std::get<1>(tempData.Replacements.at(pathSpec)) = std::make_shared<xivres::stream_as_packed_stream>(pathSpec, EmptyScd);
			}
		}

		Library.Root()->Traverse(false, [&](NestedTtmp& nestedTtmp) {
			if (!nestedTtmp.Ttmp)
				return;
			TtmpSet& ttmp = *nestedTtmp.Ttmp;

			ttmp.ForEachEntryInterruptible(false, [&](const auto& entry) {
				const auto entryPathSpec = xivres::path_spec(entry.FullPath);
				const auto pack = packOf(entryPathSpec);
				if (!pack) {
					if (!Queue.Find(entryPathSpec))
						Logger->Format<LogLevel::Warning>(LogCategory::VirtualSqPacks, "Failed to find the sqpack file {} belongs to", entry.FullPath);
					return true;
				}
				const auto& view = *pack->Views;

				if (!entry.is_textools_metadata()) {
					FindPlaceholders(view, tempData, entry.FullPath);
				} else {
					try {
						const auto metadata = ttmp.ReadMetafile(entry);
						FindPlaceholders(view, tempData, metadata.TargetImcPath);
						FindPlaceholders(view, tempData, xivres::textools::metafile::EqpPath);
						FindPlaceholders(view, tempData, xivres::textools::metafile::GmpPath);
						if (const auto estPath = xivres::textools::metafile::ex_skeleton_table_path(metadata.EstType))
							FindPlaceholders(view, tempData, estPath);
						if (const auto eqdpedit = metadata.get_span<xivres::textools::metafile::equipment_deformer_parameter_entry>(xivres::textools::metafile::meta_types::Eqdp); !eqdpedit.empty()) {
							for (const auto& v : eqdpedit) {
								FindPlaceholders(view, tempData, xivres::textools::metafile::equipment_deformer_parameter_path(metadata.ItemType, v.RaceCode));
							}
						}
					} catch (const std::exception& e) {
						Logger->Format<LogLevel::Warning>(LogCategory::VirtualSqPacks,
							"[{}] {}: failed to read metadata: {}", ttmp.DisplayName(), entry.FullPath, e.what());
					}
				}

				return true;
			});
		});

		// Release deleted modpacks only after their replaced entries are queued for reset.
		if (reconcileTtmpFiles)
			Library.ReconcileFiles();

		Library.Root()->Traverse(true, [&](NestedTtmp& nestedTtmp) {
			if (nestedTtmp.Ttmp && nestedTtmp.Ttmp->Allocated) {
				nestedTtmp.Ttmp->ForEachEntry(true, [&](const auto& entry) {
					if (packOf(xivres::path_spec(entry.FullPath)))
						SetReplacementsFromTtmpEntry(tempData, *nestedTtmp.Ttmp, entry);
				});
			}
		});

		for (const auto& [path, data] : tempData.Est)
			SetFromBuffer(tempData, path, data.data());
		if (tempData.Eqp)
			SetFromBuffer(tempData, xivres::textools::metafile::EqpPath, tempData.Eqp->data_bytes());
		if (tempData.Gmp)
			SetFromBuffer(tempData, xivres::textools::metafile::GmpPath, tempData.Gmp->data_bytes());
		for (const auto& [path, data] : tempData.Imc)
			SetFromBuffer(tempData, path, data.data());
		for (const auto& [eqdpKey, data] : tempData.Eqdp)
			SetFromBuffer(tempData, xivres::textools::metafile::equipment_deformer_parameter_path(eqdpKey.first, eqdpKey.second), data.data());

		for (const auto& pathSpec : tempData.Replacements | std::views::keys) {
			auto& [place, newEntry, description] = tempData.Replacements.at(pathSpec);
			if (!description.empty()) {
				if (newEntry)
					Logger->Format(LogCategory::VirtualSqPacks, "{}: {}", description, pathSpec);
				else
					Logger->Format(LogCategory::VirtualSqPacks, "Reset: {}", pathSpec);
			}

			if (newEntry && !place->can_take(newEntry->size())) {
				tempData.Unplaced.insert_or_assign(pathSpec, newEntry);
				place->swap_stream(nullptr);
				continue;
			}

			place->swap_stream(std::move(newEntry));
		}

		std::set<std::string> packKeys;
		for (const auto pack : packs)
			packKeys.emplace(pack->Key);
		Reservations.SetUnplaced(packKeys, std::move(tempData.Unplaced));
	}

	void FindPlaceholders(
		const xivres::sqpack::generator::sqpack_views& view,
		ApplyTempData& tempData,
		const xivres::path_spec& pathSpec
	) {
		const auto provider = view.find_entry(pathSpec);
		if (!provider)
			return;

		provider->update_path_spec(pathSpec);
		tempData.Replacements.try_emplace(pathSpec, provider, std::shared_ptr<xivres::packed_stream>(), std::string());
	}

	void SetReplacementsFromTtmpEntry(
		ApplyTempData& tempData,
		TtmpSet& ttmp,
		const xivres::textools::mods_json& entry
	) {
		try {
			if (entry.is_textools_metadata()) {
				const auto metadata = ttmp.ReadMetafile(entry);
				metadata.apply_image_change_data_edits([&]() -> xivres::image_change_data::file& {
					const auto imcPath = metadata.TargetImcPath;
					if (const auto it = tempData.Imc.find(imcPath); it == tempData.Imc.end())
						return tempData.Imc[imcPath] = xivres::image_change_data::file(*GetOriginalEntry(metadata.SourceImcPath));
					else
						return it->second;
				});
				metadata.apply_equipment_deformer_parameter_edits([&](auto type, auto race) -> xivres::equipment_deformer_parameter_file& {
					const auto key = std::make_pair(type, race);
					if (const auto it = tempData.Eqdp.find(key); it == tempData.Eqdp.end()) {
						auto& eqdp = tempData.Eqdp[key] = xivres::equipment_deformer_parameter_file(*GetOriginalEntry(xivres::textools::metafile::equipment_deformer_parameter_path(type, race)));
						eqdp.expand_or_collapse(true);
						return eqdp;
					} else
						return it->second;
				});
				if (metadata.has_equipment_parameter_edits()) {
					if (!tempData.Eqp)
						tempData.Eqp = xivres::equipment_and_gimmick_parameter_file(*GetOriginalEntry(xivres::textools::metafile::EqpPath)).expand_or_collapse(true);
					metadata.apply_equipment_parameter_edits(*tempData.Eqp);
				}
				if (metadata.has_gimmick_parameter_edits()) {
					if (!tempData.Gmp)
						tempData.Gmp = xivres::equipment_and_gimmick_parameter_file(*GetOriginalEntry(xivres::textools::metafile::GmpPath)).expand_or_collapse(true);
					metadata.apply_gimmick_parameter_edits(*tempData.Gmp);
				}

				const auto estPath = xivres::textools::metafile::ex_skeleton_table_path(metadata.EstType);
				if (estPath) {
					if (const auto it = tempData.Est.find(estPath); it == tempData.Est.end())
						metadata.apply_ex_skeleton_table_edits(tempData.Est[estPath] = xivres::ex_skeleton_table_file(*GetOriginalEntry(estPath)));
					else
						metadata.apply_ex_skeleton_table_edits(it->second);
				}
			} else {
				auto packed = std::make_shared<xivres::stream_as_packed_stream>(
					entry.FullPath,
					std::shared_ptr<const xivres::stream>(ttmp.DataStream->substream(entry.ModOffset, entry.ModSize))
				);

				const auto entryIt = tempData.Replacements.find(entry.FullPath);
				if (entryIt == tempData.Replacements.end()) {
					tempData.Unplaced.insert_or_assign(entry.FullPath, std::move(packed));
					return;
				}

				std::get<1>(entryIt->second) = std::move(packed);
				std::get<2>(entryIt->second) = ttmp.DisplayName();
			}
		} catch (const std::exception& e) {
			Logger->Format<LogLevel::Warning>(LogCategory::VirtualSqPacks,
				"[{}] {}: failed to apply entry: {}", ttmp.DisplayName(), entry.FullPath, e.what());
		}
	}

	void SetFromBuffer(
		ApplyTempData& tempData,
		const std::string& path,
		const std::vector<uint8_t>& data
	) {
		const auto pathSpec = xivres::path_spec(path);

		const auto entryIt = tempData.Replacements.find(pathSpec);
		if (entryIt == tempData.Replacements.end())
			return;

		auto merged = std::make_shared<xivres::memory_stream>(data);
		merged->emplace_tag<SourceNoteTag>("metadata from modpacks");
		std::get<1>(entryIt->second) = std::make_shared<xivres::passthrough_packed_stream<xivres::standard_passthrough_packer>>(path, std::move(merged));
		std::get<2>(entryIt->second) = "Metadata";
	}

	void CheckTtmpAllocation(TtmpSet& item) {
		item.Allocated = item.ForEachEntryInterruptible(false, [&](const auto& entry) {
			if (entry.is_textools_metadata())
				return true;

			const auto pathSpec = xivres::path_spec(entry.FullPath);
			const auto pack = Queue.Find(pathSpec);
			if (!pack)
				return true;
			const auto views = Queue.EnsureBuilt(*pack);
			if (!views)
				return false;

			if (const auto entryInfo = views->find_entry(pathSpec);
				entryInfo
				&& entry.ModSize >= 0
				&& static_cast<uint64_t>(entry.ModSize) <= static_cast<uint64_t>((std::numeric_limits<std::streamsize>::max)())
				&& entryInfo->can_take(static_cast<std::streamsize>(entry.ModSize)))
				return true;

			return Reservations.HasStandIn(pathSpec, entry.ModSize);
		});
	}
};

XivAlexander::Apps::MainApp::Features::Modding::VirtualSqPacks::VirtualSqPacks(App& app, std::filesystem::path sqpackPath, SqpackRebuildLock& ioGate, HANDLE hCancelEvent)
	: m_pImpl(std::make_unique<Implementation>(app, this, std::move(sqpackPath), ioGate, hCancelEvent)) {}

XivAlexander::Apps::MainApp::Features::Modding::VirtualSqPacks::~VirtualSqPacks() = default;

std::shared_ptr<xivres::stream> XivAlexander::Apps::MainApp::Features::Modding::VirtualSqPacks::OpenStream(const std::filesystem::path& path) {
	try {
		const auto fileToOpen = absolute(path);
		const auto recreatedFilePath = m_pImpl->SqpackPath / fileToOpen.parent_path().filename() / fileToOpen.filename();
		const auto indexFile = std::filesystem::path(recreatedFilePath).replace_extension(L".index");
		const auto index2File = std::filesystem::path(recreatedFilePath).replace_extension(L".index2");
		if (!exists(indexFile) && !exists(index2File))
			return nullptr;

		int pathType = Implementation::PathTypeInvalid;

		if (fileToOpen == indexFile) {
			pathType = Implementation::PathTypeIndex;
		} else if (fileToOpen == index2File) {
			pathType = Implementation::PathTypeIndex2;
		} else {
			for (auto i = 0; i < 8; ++i) {
				const auto datFile = std::filesystem::path(recreatedFilePath).replace_extension(std::format(L".dat{}", i));
				if (fileToOpen == datFile) {
					pathType = i;
					break;
				}
			}
		}

		if (pathType == Implementation::PathTypeInvalid)
			return nullptr;

		const auto pack = m_pImpl->Queue.Find(index2File);
		const auto views = pack ? m_pImpl->Queue.EnsureBuilt(*pack) : nullptr;
		if (!views)
			return nullptr;

		std::shared_ptr<xivres::stream> stream;
		switch (pathType) {
			case Implementation::PathTypeIndex:
				stream = views->Index1;
				break;

			case Implementation::PathTypeIndex2:
				stream = views->Index2;
				break;

			default:
				if (pathType < 0 || static_cast<size_t>(pathType) >= views->Data.size())
					throw std::runtime_error("invalid #");
				stream = views->Data[pathType];
				break;
		}

		if (!stream)
			return nullptr;

		m_pImpl->Logger->Format<LogLevel::Info>(LogCategory::VirtualSqPacks,
			"Taking control of {}/{} (parent: {}/{}, type: {})",
			fileToOpen.parent_path().filename(), fileToOpen.filename(),
			indexFile.parent_path().filename(), indexFile.filename(),
			pathType);

		return stream;
	} catch (const Utils::Win32::Error& e) {
		m_pImpl->Logger->Format<LogLevel::Warning>(LogCategory::VirtualSqPacks, L"CreateFileW: {}, Message: {}", path.wstring(), e.what());
	} catch (const std::exception& e) {
		m_pImpl->Logger->Format<LogLevel::Warning>(LogCategory::VirtualSqPacks, "CreateFileW: {}, Message: {}", path.wstring(), e.what());
	}
	return nullptr;
}

bool XivAlexander::Apps::MainApp::Features::Modding::VirtualSqPacks::EntryExists(const xivres::path_spec& pathSpec) const {
	const auto pack = m_pImpl->Queue.Find(pathSpec);
	const auto views = pack ? m_pImpl->Queue.EnsureBuilt(*pack) : nullptr;
	return views && views->find_entry(pathSpec) != nullptr;
}

std::string XivAlexander::Apps::MainApp::Features::Modding::VirtualSqPacks::DescribeEntrySource(const xivres::path_spec& pathSpec) const {
	const auto pack = m_pImpl->Queue.Find(pathSpec);
	const auto views = pack ? m_pImpl->Queue.EnsureBuilt(*pack) : nullptr;
	const auto entry = views ? views->find_entry(pathSpec) : nullptr;
	if (!entry)
		return {};

	const auto source = entry->source();
	std::string text;
	if (!source.Path.empty()) {
		const auto relative = source.Path.lexically_relative(m_pImpl->SqpackPath);
		if (!relative.empty() && !relative.native().starts_with(L".."))
			return {};

		text = Utils::ToUtf8(source.Path);
		if (source.Offset)
			text += std::format("@0x{:X}", source.Offset);
	}
	if (const auto note = source.find_tag<SourceNoteTag>())
		text = text.empty() ? note->Value : std::format("{} ({})", note->Value, text);
	if (const auto modpack = source.find_tag<ModpackNameTag>())
		text = text.empty() ? modpack->Value : std::format("{} ({})", modpack->Value, text);
	return text;
}

std::string XivAlexander::Apps::MainApp::Features::Modding::VirtualSqPacks::FindFutureReservationFor(const xivres::path_spec& pathSpec) const {
	if (const auto pack = m_pImpl->Queue.Find(pathSpec))
		m_pImpl->Queue.EnsureBuilt(*pack);
	return m_pImpl->Reservations.Find(pathSpec);
}

std::string XivAlexander::Apps::MainApp::Features::Modding::VirtualSqPacks::ReserveCrossSqpack(const xivres::path_spec& requested, const xivres::path_spec& target) const {
	const auto requestedPack = m_pImpl->Queue.Find(requested);
	const auto targetPack = m_pImpl->Queue.Find(target);
	if (!requestedPack || !targetPack || requestedPack == targetPack)
		return {};

	const auto targetViews = m_pImpl->Queue.EnsureBuilt(*targetPack);
	if (!targetViews || !m_pImpl->Queue.EnsureBuilt(*requestedPack))
		return {};

	const auto entry = targetViews->find_entry(target);
	if (!entry)
		return {};

	// The views outlive the stand-ins, and reading the entry itself gives whatever it carries at the time.
	return m_pImpl->Reservations.Lend(requested, target, std::shared_ptr<const xivres::packed_stream>(std::shared_ptr<void>(), entry));
}

std::unique_lock<std::recursive_mutex> XivAlexander::Apps::MainApp::Features::Modding::VirtualSqPacks::LockTtmps() const {
	return m_pImpl->Queue.Lock();
}

void XivAlexander::Apps::MainApp::Features::Modding::VirtualSqPacks::AddNewTtmp(const std::filesystem::path& ttmplPath, bool reflectImmediately) {
	m_pImpl->Queue.EnsureAllBuilt();

	{
		const auto lock = LockTtmps();
		const auto added = m_pImpl->Library.Add(ttmplPath);
		if (!added)
			return;

		m_pImpl->CheckTtmpAllocation(*added->Ttmp);
	}

	if (reflectImmediately)
		m_pImpl->ReflectUsedEntries();
}

void XivAlexander::Apps::MainApp::Features::Modding::VirtualSqPacks::DeleteTtmp(const std::filesystem::path& ttmpl, bool reflectImmediately) {
	{
		const auto lock = LockTtmps();
		m_pImpl->Library.Delete(ttmpl);
	}
	if (reflectImmediately)
		m_pImpl->ReflectUsedEntries();
}

void XivAlexander::Apps::MainApp::Features::Modding::VirtualSqPacks::RescanTtmp(Window::ProgressPopupWindow& progressWindow) {
	{
		const auto lock = LockTtmps();
		m_pImpl->Library.Rescan(progressWindow);
	}
	m_pImpl->Sources.RescanReplacementRoots();
	m_pImpl->ReflectUsedEntries();
}

std::shared_ptr<XivAlexander::Apps::MainApp::Features::Modding::NestedTtmp> XivAlexander::Apps::MainApp::Features::Modding::VirtualSqPacks::GetTtmps() const {
	return m_pImpl->Library.Root();
}

void XivAlexander::Apps::MainApp::Features::Modding::VirtualSqPacks::ApplyTtmpChanges(NestedTtmp& nestedTtmp, bool announce) {
	{
		const auto lock = LockTtmps();
		m_pImpl->Library.SaveChoices(nestedTtmp);
	}
	if (announce)
		m_pImpl->ReflectUsedEntries();
}

std::vector<std::filesystem::path> XivAlexander::Apps::MainApp::Features::Modding::VirtualSqPacks::GetTtmpSearchDirectories() const {
	return m_pImpl->Library.SearchDirectories();
}

void XivAlexander::Apps::MainApp::Features::Modding::VirtualSqPacks::RenameTtmp(const std::shared_ptr<NestedTtmp>& item, const std::wstring& newName) {
	// Reject invalid names before pausing the game. The library rechecks once paused.
	{
		const auto lock = LockTtmps();
		m_pImpl->Library.ValidateRename(*item, newName);
	}
	m_pImpl->ChangeTtmpLayout([&](bool& changed) {
		changed = m_pImpl->Library.Rename(item, newName);
	});
}

void XivAlexander::Apps::MainApp::Features::Modding::VirtualSqPacks::MoveTtmps(const std::vector<std::shared_ptr<NestedTtmp>>& items, const std::filesystem::path& folderDir) {
	struct OrdinalLessI {
		bool operator()(const std::wstring& l, const std::wstring& r) const {
			return CompareStringOrdinal(l.data(), static_cast<int>(l.size()), r.data(), static_cast<int>(r.size()), TRUE) == CSTR_LESS_THAN;
		}
	};

	std::vector<std::shared_ptr<NestedTtmp>> toMove;
	{
		const auto lock = LockTtmps();
		std::set<std::wstring, OrdinalLessI> names;
		for (const auto& item : items) {
			if (!item || std::ranges::find(toMove, item) != toMove.end())
				continue;

			auto inOtherItem = false;
			for (auto parent = item->Parent; parent && !inOtherItem; parent = parent->Parent)
				inOtherItem = std::ranges::find(items, parent) != items.end();
			if (inOtherItem)
				continue;

			m_pImpl->Library.ValidateMove(*item, folderDir);

			if (!names.insert(item->Path.filename().wstring()).second) {
				throw std::invalid_argument(m_pImpl->Config->Runtime.FormatStringResUtf8(IDS_TTMP_ERROR_DUPLICATENAMES,
					item->Path.filename().wstring()));
			}

			toMove.emplace_back(item);
		}
	}
	if (toMove.empty())
		return;

	m_pImpl->ChangeTtmpLayout([&](bool& changed) {
		for (const auto& item : toMove) {
			if (m_pImpl->Library.Move(item, folderDir))
				changed = true;
		}
	});
}

std::filesystem::path XivAlexander::Apps::MainApp::Features::Modding::VirtualSqPacks::CreateTtmpFolder(const std::filesystem::path& parentDir, const std::wstring& name, const std::vector<std::shared_ptr<NestedTtmp>>& items) {
	std::filesystem::path path;
	{
		const auto lock = LockTtmps();
		path = m_pImpl->Library.CreateFolder(parentDir, name);
	}
	if (items.empty())
		return path;

	try {
		MoveTtmps(items, path);
	} catch (...) {
		if (std::error_code ec; is_empty(path, ec) && !ec)
			remove(path, ec);
		throw;
	}
	return path;
}

void XivAlexander::Apps::MainApp::Features::Modding::VirtualSqPacks::SetTtmpOrder(const std::shared_ptr<NestedTtmp>& folder, const std::vector<std::shared_ptr<NestedTtmp>>& children) {
	{
		const auto lock = LockTtmps();
		m_pImpl->Library.ValidateOrder(*folder, children);
	}
	m_pImpl->ChangeTtmpLayout([&](bool& changed) {
		m_pImpl->Library.SetOrder(folder, children);
		changed = true;
	});
}
