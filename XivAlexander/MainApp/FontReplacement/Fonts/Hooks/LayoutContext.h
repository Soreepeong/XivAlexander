#pragma once

#include "MainApp/FontReplacement/Fonts/Enums/ItalicMode.h"
#include "MainApp/FontReplacement/FontStructs.h"
#include "MainApp/FontReplacement/Utilities/Misc.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	// Per-layout state tracking the active character, scale, bold, and italic flags on the game thread.
	class LayoutContext {
	public:
		struct Call {
			const uint8_t* Character = nullptr;
			bool MeasuringOnly = false;
			uintptr_t State = 0;
			bool ItalicCleared = false;
		};

	private:
		static constexpr uint32_t ItalicFlag = 0x08000000;
		static constexpr uint32_t BoldFlag = 0x04000000;

		int m_stateFlags = -1;
		int m_setFlags = -1;

		int m_nodeTextFlags = 0;
		uint8_t m_nodeBoldFlag = 0;
		int m_nodeTransform = 0;
		int m_setUnscaledSizeY = 0;
		int m_setPickScale = 0;

		Call m_call;
		bool m_wrapping = false;

	public:
		LayoutContext();
		LayoutContext(const LayoutContext&) = delete;
		LayoutContext& operator=(const LayoutContext&) = delete;

		[[nodiscard]] bool Wrapping() const { return m_wrapping; }
		[[nodiscard]] const uint8_t* Character() const { return m_call.Character; }
		[[nodiscard]] bool MeasuringOnly() const { return m_call.MeasuringOnly; }
		[[nodiscard]] bool IsBold() const { return m_stateFlags >= 0 && m_call.State && (At<uint32_t>(m_call.State + m_stateFlags) & BoldFlag); }
		[[nodiscard]] float& PickScaleOf(GameFontSet* set) const { return At<float>(set, m_setPickScale); }
		[[nodiscard]] bool HasPickScale(GameFontSet* set) const;

		Call EnterCharacter(const uint8_t* character, bool measuringOnly, uintptr_t state);
		void LeaveCharacter(const Call& outer);

		bool EnterWrap(bool wrapping);
		void LeaveWrap(bool outer) { m_wrapping = outer; }

		[[nodiscard]] bool IsWrapMeasure(GameFontSet* set) const;

		// Effective pixel size to pick a copy for (using PickScale or LargestScale for unscaled layouts).
		[[nodiscard]] float PickSizeOf(GameFontSet* set) const;

		[[nodiscard]] ItalicMode ItalicModeOf(GameFontSet* set) const;

		// Temporarily clears the italic bit so real italic glyphs are not sheared again.
		void ClearItalic();

		void ApplyNodeBold(GameFontSet* set, uintptr_t node) const;
		[[nodiscard]] float NodeScaleOf(uintptr_t node) const;

	private:
		void SetStateItalic(uintptr_t state, bool value) const;
	};
}
