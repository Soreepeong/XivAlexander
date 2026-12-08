#include "pch.h"
#include "MainApp/Modding/NestedTtmp.h"

namespace XivAlexander::Apps::MainApp::Features::Modding {
	void NestedTtmp::Traverse(bool traverseEnabledOnly, const std::function<void(NestedTtmp&)>& cb) {
		if (traverseEnabledOnly && !Enabled)
			return;
		cb(*this);
		if (Children)
			for (auto& t : *Children)
				t->Traverse(traverseEnabledOnly, cb);
	}

	NestedTtmp::TraverseCallbackResult NestedTtmp::TraverseInterruptible(bool traverseEnabledOnly, const std::function<TraverseCallbackResult(NestedTtmp&)>& cb) {
		if (traverseEnabledOnly && !Enabled)
			return TraverseCallbackResult::Continue;
		if (const auto res = cb(*this); res != TraverseCallbackResult::Continue)
			return res;
		if (Children) {
			for (auto it = Children->begin(); it != Children->end();) {
				switch ((*it)->TraverseInterruptible(traverseEnabledOnly, cb)) {
					case TraverseCallbackResult::Break:
						return TraverseCallbackResult::Break;
					case TraverseCallbackResult::Delete:
						it = Children->erase(it);
						break;
					default:
						++it;
				}
			}
			return TraverseCallbackResult::Continue;
		}
		return TraverseCallbackResult::Continue;
	}

	NestedTtmp::TraverseCallbackResult NestedTtmp::TraverseInterruptible(bool traverseEnabledOnly, const std::function<TraverseCallbackResult(const NestedTtmp&)>& cb) const {
		if (traverseEnabledOnly && !Enabled)
			return TraverseCallbackResult::Continue;
		if (const auto res = cb(*this); res != TraverseCallbackResult::Continue)
			return res;
		if (Children) {
			for (const auto& t : *Children) {
				switch (std::as_const(*t).TraverseInterruptible(traverseEnabledOnly, cb)) {
					case TraverseCallbackResult::Break:
						return TraverseCallbackResult::Break;
					case TraverseCallbackResult::Delete:
						throw std::runtime_error("Cannot delete from const");
					case TraverseCallbackResult::Continue:
						break;
				}
			}
			return TraverseCallbackResult::Continue;
		}
		return TraverseCallbackResult::Continue;
	}

	void NestedTtmp::Sort() {
		if (!Children)
			return;
		std::sort(Children->begin(), Children->end(), [](const auto& l, const auto& r) {
			if (l->Index != r->Index)
				return l->Index < r->Index;

			const auto& ln = l->Path.native();
			const auto& rn = r->Path.native();
			if (const auto res = CompareStringOrdinal(ln.data(), static_cast<int>(ln.size()), rn.data(), static_cast<int>(rn.size()), TRUE); res != CSTR_EQUAL)
				return res == CSTR_LESS_THAN;
			return ln < rn;
		});
	}

	std::shared_ptr<NestedTtmp> NestedTtmp::Find(const std::filesystem::path& path) {
		if (IsGroup())
			for (auto& child : *Children)
				if (std::error_code ec; equivalent(child->Path, path, ec) && !ec)
					return child;
		return nullptr;
	}

	void NestedTtmp::RemoveEmptyChildren() {
		if (!Children)
			return;
		for (auto it = Children->begin(); it != Children->end();) {
			auto& t = **it;
			t.RemoveEmptyChildren();
			if (!t.Ttmp && (!t.Children || t.Children->empty())) {
				t.Parent = nullptr;
				it = Children->erase(it);
			} else
				++it;
		}
	}
}
