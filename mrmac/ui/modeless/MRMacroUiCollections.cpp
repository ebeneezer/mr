#include "MRMacroModelessControls.hpp"

#include "MRVMModelessUiRuntime.hpp"

#define Uses_TDrawBuffer
#define Uses_TEvent
#define Uses_TGroup
#define Uses_TKeys
#define Uses_TPoint
#define Uses_TRect
#define Uses_TScrollBar
#define Uses_TView
#include <tvision/tv.h>

#include <algorithm>
#include <cstdlib>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace {

constexpr int kMaximumTreeNodes = 256;
constexpr int kMaximumTableColumns = 16;
constexpr int kMaximumTableRows = 512;

struct MacroUiTreeNode {
	std::string id;
	std::string text;
	int parent = -1;
	int firstChild = -1;
	int depth = 0;
	int visibleIndex = -1;
	bool expanded = false;
};

struct MacroUiTableColumn {
	std::string title;
	int width = 8;
};

struct MacroUiTableRow {
	std::string id;
	std::vector<std::string> cells;
};

// ID views borrow the input only for validation. A displayed node owns its text.
bool parseTreeItems(const std::vector<std::string> &values, std::vector<MacroUiTreeNode> *nodes) {
	std::unordered_map<std::string_view, int> knownIds;

	if (nodes != nullptr) nodes->clear();
	if (values.size() > kMaximumTreeNodes) return false;
	knownIds.reserve(values.size());
	if (nodes != nullptr) nodes->reserve(values.size());
	for (std::size_t index = 0; index < values.size(); ++index) {
		const std::string_view item = values[index];
		if (item.substr(0, 5) != "TREE\t") return false;
		const std::size_t idEnd = item.find('\t', 5);
		if (idEnd == std::string_view::npos || idEnd == 5) return false;
		const std::size_t parentEnd = item.find('\t', idEnd + 1);
		if (parentEnd == std::string_view::npos) return false;
		const std::size_t textEnd = item.find('\t', parentEnd + 1);
		if (textEnd == std::string_view::npos || textEnd == parentEnd + 1 || textEnd + 2 != item.size()) return false;
		if (item.back() != '0' && item.back() != '1') return false;

		const std::string_view id = item.substr(5, idEnd - 5);
		const std::string_view parentId = item.substr(idEnd + 1, parentEnd - idEnd - 1);
		int parent = -1;
		if (!parentId.empty()) {
			const auto found = knownIds.find(parentId);
			if (found == knownIds.end()) return false;
			parent = found->second;
		}
		if (!knownIds.emplace(id, static_cast<int>(index)).second) return false;
		if (nodes == nullptr) continue;

		MacroUiTreeNode &node = nodes->emplace_back();
		node.id = id;
		node.text = item.substr(parentEnd + 1, textEnd - parentEnd - 1);
		node.expanded = item.back() == '1';
		node.parent = parent;
		if (parent >= 0) {
			MacroUiTreeNode &ancestor = (*nodes)[static_cast<std::size_t>(parent)];
			node.depth = ancestor.depth + 1;
			if (ancestor.firstChild < 0) ancestor.firstChild = static_cast<int>(index);
		}
	}
	return true;
}

bool parseTableItems(const std::vector<std::string> &values, std::vector<MacroUiTableColumn> &columns, std::vector<MacroUiTableRow> *rows) {
	std::unordered_set<std::string_view> rowIds;

	columns.clear();
	if (rows != nullptr) rows->clear();
	if (values.size() > kMaximumTableColumns + kMaximumTableRows) return false;
	for (std::size_t index = 0; index < values.size(); ++index) {
		const std::string_view item = values[index];
		const std::size_t firstTab = item.find('\t');
		if (firstTab == std::string_view::npos) return false;
		const std::size_t secondTab = item.find('\t', firstTab + 1);
		if (secondTab == std::string_view::npos || secondTab == firstTab + 1) return false;
		const std::string_view kind = item.substr(0, firstTab);
		const std::string_view name = item.substr(firstTab + 1, secondTab - firstTab - 1);
		const std::string_view data = item.substr(secondTab + 1);
		if (kind == "TABLE_COLUMN") {
			if (!rowIds.empty() || columns.size() >= kMaximumTableColumns || data.find('\t') != std::string_view::npos) return false;
			// The width is the terminal field of the original null-terminated string.
			char *end = nullptr;
			const long width = std::strtol(data.data(), &end, 10);
			if (*end != EOS || width < 1 || width > 80) return false;
			columns.push_back({std::string(name), static_cast<int>(width)});
			continue;
		}
		if (kind != "TABLE_ROW" || columns.empty()) return false;
		if (rowIds.empty()) {
			const std::size_t rowCount = values.size() - index;
			if (rowCount > kMaximumTableRows) return false;
			rowIds.reserve(rowCount);
			if (rows != nullptr) rows->reserve(rowCount);
		}
		if (!rowIds.insert(name).second) return false;
		if (rows == nullptr) {
			if (static_cast<std::size_t>(std::count(data.begin(), data.end(), '\t')) + 1 != columns.size()) return false;
			continue;
		}

		MacroUiTableRow &row = rows->emplace_back();
		row.id = name;
		row.cells.reserve(columns.size());
		std::size_t begin = 0;
		for (;;) {
			if (row.cells.size() >= columns.size()) return false;
			const std::size_t tab = data.find('\t', begin);
			row.cells.emplace_back(data.substr(begin, tab - begin));
			if (tab == std::string_view::npos) break;
			begin = tab + 1;
		}
		if (row.cells.size() != columns.size()) return false;
	}
	return !columns.empty();
}

class MRMacroUiTreeView final : public TView {
  public:
	MRMacroUiTreeView(const TRect &bounds, TScrollBar *ownerScrollBar, std::vector<std::string> values, ushort command, std::string ownerWindowId, int ownerControlId) : TView(bounds), scrollBar(ownerScrollBar), activateCommand(command), windowId(std::move(ownerWindowId)), controlId(ownerControlId) {
		options |= ofSelectable;
		eventMask |= evMouseDown | evMouseWheel | evKeyDown | evBroadcast;
		setItems(std::move(values), 1);
	}

	void draw() override {
		const TColorAttr normal = getColor(1);
		const TColorAttr selected = getColor(3);

		updateScrollBar();
		int row = 0;
		for (; row < size.y; ++row) {
			const int visibleIndex = scrollOffset + row;

			if (visibleIndex < 0 || static_cast<std::size_t>(visibleIndex) >= visibleNodeIndices.size()) break;
			drawNode(static_cast<short>(row), visibleNodeIndices[static_cast<std::size_t>(visibleIndex)], visibleIndex == selectedIndex ? selected : normal);
		}
		for (; row < size.y; ++row) drawBlankRow(static_cast<short>(row), normal);
	}

	void handleEvent(TEvent &event) override {
		if (event.what == evMouseDown && containsMouse(event)) {
			const TPoint point = makeLocal(event.mouse.where);
			const int visibleIndex = scrollOffset + point.y;

			if (visibleIndex >= 0 && static_cast<std::size_t>(visibleIndex) < visibleNodeIndices.size()) {
				selectedIndex = visibleIndex;
				if (point.x <= nodeToggleColumn(visibleNodeIndices[static_cast<std::size_t>(visibleIndex)])) toggleSelectedNode();
				else if ((event.mouse.eventFlags & meDoubleClick) != 0) sendMacroUiActivationCommand(this, activateCommand);
				storeSelection();
				drawView();
			}
			clearEvent(event);
			return;
		}
		if (event.what == evMouseWheel && containsMouse(event)) {
			setScrollOffset(scrollOffset + (event.mouse.wheel == mwUp || event.mouse.wheel == mwLeft ? -1 : 1));
			clearEvent(event);
			return;
		}
		if (event.what == evKeyDown) {
			const ushort key = ctrlToArrow(event.keyDown.keyCode);

			if (moveSelection(key)) {
				clearEvent(event);
				return;
			}
			if (key == kbEnter) {
				sendMacroUiActivationCommand(this, activateCommand);
				clearEvent(event);
				return;
			}
		}
		if (event.what == evBroadcast && event.message.command == cmScrollBarChanged && event.message.infoPtr == scrollBar) {
			setScrollOffset(scrollBar != nullptr ? scrollBar->value : 0);
			clearEvent(event);
			return;
		}
		TView::handleEvent(event);
	}

	void setItems(std::vector<std::string> values, int start) {
		if (!parseTreeItems(values, &nodes)) nodes.clear();
		restoreExpansionState();
		rebuildVisibleNodes();
		selectedIndex = selectedIndexFromState();
		if (selectedIndex < 0) selectedIndex = visibleNodeIndices.empty() ? 0 : std::clamp(start, 1, static_cast<int>(visibleNodeIndices.size())) - 1;
		ensureSelectedVisible();
		storeSelection();
		drawView();
	}

	void refreshItems(std::vector<std::string> values) {
		const std::string savedNodeId = selectedText();
		const int savedScrollOffset = scrollOffset;

		if (!parseTreeItems(values, &nodes)) nodes.clear();
		restoreExpansionState();
		rebuildVisibleNodes();
		selectedIndex = selectedIndexFromState();
		if (selectedIndex < 0) selectedIndex = visibleIndexForNode(savedNodeId);
		if (selectedIndex < 0) selectedIndex = visibleNodeIndices.empty() ? 0 : std::min(savedScrollOffset, static_cast<int>(visibleNodeIndices.size()) - 1);
		scrollOffset = std::max(0, std::min(savedScrollOffset, maxScrollOffset()));
		ensureSelectedVisible();
		storeSelection();
		drawView();
	}

	int selectedIndexValue() const noexcept {
		return visibleNodeIndices.empty() ? 0 : selectedIndex + 1;
	}

	std::string selectedText() const {
		if (selectedIndex < 0 || static_cast<std::size_t>(selectedIndex) >= visibleNodeIndices.size()) return std::string();
		return nodes[static_cast<std::size_t>(visibleNodeIndices[static_cast<std::size_t>(selectedIndex)])].id;
	}

  private:
	void drawBlankRow(short row, TColorAttr attr) {
		TDrawBuffer buffer;

		buffer.moveChar(0, ' ', attr, size.x);
		writeLine(0, row, size.x, 1, buffer);
	}

	void drawNode(short row, int nodeIndex, TColorAttr attr) {
		TDrawBuffer buffer;
		const MacroUiTreeNode &node = nodes[static_cast<std::size_t>(nodeIndex)];
		const int textColumn = std::min(static_cast<int>(size.x), node.depth * 2 + 2);

		buffer.moveChar(0, ' ', attr, size.x);
		if (textColumn >= 2 && node.firstChild >= 0) buffer.moveChar(static_cast<ushort>(textColumn - 2), node.expanded ? '-' : '+', attr, 1);
		if (textColumn < size.x) buffer.moveStr(static_cast<ushort>(textColumn), node.text.c_str(), attr, static_cast<ushort>(size.x - textColumn));
		writeLine(0, row, size.x, 1, buffer);
	}

	bool moveSelection(ushort key) {
		if (visibleNodeIndices.empty()) return false;
		const int oldIndex = selectedIndex;

		switch (key) {
			case kbUp:
				selectedIndex = std::max(0, selectedIndex - 1);
				break;
			case kbDown:
				selectedIndex = std::min(static_cast<int>(visibleNodeIndices.size()) - 1, selectedIndex + 1);
				break;
			case kbHome:
				selectedIndex = 0;
				break;
			case kbEnd:
				selectedIndex = static_cast<int>(visibleNodeIndices.size()) - 1;
				break;
			case kbPgUp:
				selectedIndex = std::max(0, selectedIndex - visibleRows());
				break;
			case kbPgDn:
				selectedIndex = std::min(static_cast<int>(visibleNodeIndices.size()) - 1, selectedIndex + visibleRows());
				break;
			case kbLeft:
				collapseOrSelectParent();
				break;
			case kbRight:
				expandOrSelectChild();
				break;
			default:
				return false;
		}
		ensureSelectedVisible();
		storeSelection();
		if (selectedIndex != oldIndex || key == kbLeft || key == kbRight) drawView();
		return true;
	}

	void collapseOrSelectParent() {
		const int nodeIndex = visibleNodeIndices[static_cast<std::size_t>(selectedIndex)];
		MacroUiTreeNode &node = nodes[static_cast<std::size_t>(nodeIndex)];

		if (node.expanded && node.firstChild >= 0) {
			node.expanded = false;
			storeExpansion(nodeIndex);
			rebuildVisibleNodes();
			return;
		}
		if (node.parent >= 0) selectedIndex = nodes[static_cast<std::size_t>(node.parent)].visibleIndex;
	}

	void expandOrSelectChild() {
		const int nodeIndex = visibleNodeIndices[static_cast<std::size_t>(selectedIndex)];
		MacroUiTreeNode &node = nodes[static_cast<std::size_t>(nodeIndex)];

		if (node.firstChild < 0) return;
		if (!node.expanded) {
			node.expanded = true;
			storeExpansion(nodeIndex);
			rebuildVisibleNodes();
			return;
		}
		selectedIndex = nodes[static_cast<std::size_t>(node.firstChild)].visibleIndex;
	}

	void toggleSelectedNode() {
		if (visibleNodeIndices.empty()) return;
		const int nodeIndex = visibleNodeIndices[static_cast<std::size_t>(selectedIndex)];

		MacroUiTreeNode &node = nodes[static_cast<std::size_t>(nodeIndex)];
		if (node.firstChild < 0) return;
		node.expanded = !node.expanded;
		storeExpansion(nodeIndex);
		rebuildVisibleNodes();
		selectedIndex = node.visibleIndex;
		ensureSelectedVisible();
	}

	void rebuildVisibleNodes() {
		visibleNodeIndices.clear();
		visibleNodeIndices.reserve(nodes.size());
		// Parents are declared before children, even when siblings are interleaved.
		for (std::size_t index = 0; index < nodes.size(); ++index) {
			MacroUiTreeNode &node = nodes[index];
			if (node.parent >= 0) {
				const MacroUiTreeNode &parent = nodes[static_cast<std::size_t>(node.parent)];
				if (parent.visibleIndex < 0 || !parent.expanded) {
					node.visibleIndex = -1;
					continue;
				}
			}
			node.visibleIndex = static_cast<int>(visibleNodeIndices.size());
			visibleNodeIndices.push_back(static_cast<int>(index));
		}
	}

	int visibleIndexForNode(const std::string &id) const {
		for (std::size_t index = 0; index < visibleNodeIndices.size(); ++index)
			if (nodes[static_cast<std::size_t>(visibleNodeIndices[index])].id == id) return static_cast<int>(index);
		return -1;
	}

	int selectedIndexFromState() const {
		std::string nodeId;

		if (windowId.empty() || !mrvmReadModelessWindowTreeSelection(windowId, controlId, nodeId)) return -1;
		return visibleIndexForNode(nodeId);
	}

	void restoreExpansionState() {
		if (windowId.empty()) return;
		for (std::size_t index = 0; index < nodes.size(); ++index) {
			bool expanded = false;

			if (mrvmReadModelessWindowTreeExpansion(windowId, controlId, nodes[index].id, expanded)) nodes[index].expanded = expanded;
		}
	}

	void storeSelection() const {
		if (windowId.empty()) return;
		const std::string id = selectedText();
		if (!id.empty()) mrvmStoreModelessWindowTreeSelection(windowId, controlId, id);
	}

	void storeExpansion(int nodeIndex) const {
		const MacroUiTreeNode &node = nodes[static_cast<std::size_t>(nodeIndex)];

		if (!windowId.empty()) mrvmStoreModelessWindowTreeExpansion(windowId, controlId, node.id, node.expanded);
	}

	int nodeToggleColumn(int nodeIndex) const {
		return std::min(static_cast<int>(size.x) - 1, nodes[static_cast<std::size_t>(nodeIndex)].depth * 2);
	}

	int visibleRows() const noexcept {
		return std::max(1, static_cast<int>(size.y));
	}

	int maxScrollOffset() const noexcept {
		return std::max(0, static_cast<int>(visibleNodeIndices.size()) - visibleRows());
	}

	void setScrollOffset(int value) {
		const int clamped = std::max(0, std::min(value, maxScrollOffset()));

		if (clamped == scrollOffset) return;
		scrollOffset = clamped;
		updateScrollBar();
		drawView();
	}

	void updateScrollBar() {
		if (scrollBar == nullptr) return;
		if (maxScrollOffset() == 0) {
			scrollBar->hide();
			return;
		}
		scrollBar->show();
		scrollBar->setParams(scrollOffset, 0, maxScrollOffset(), visibleRows(), 1);
	}

	void ensureSelectedVisible() {
		if (visibleNodeIndices.empty()) {
			scrollOffset = 0;
			return;
		}
		if (selectedIndex < scrollOffset) scrollOffset = selectedIndex;
		else if (selectedIndex >= scrollOffset + visibleRows())
			scrollOffset = selectedIndex - visibleRows() + 1;
		scrollOffset = std::max(0, std::min(scrollOffset, maxScrollOffset()));
		updateScrollBar();
	}

	std::vector<MacroUiTreeNode> nodes;
	std::vector<int> visibleNodeIndices;
	TScrollBar *scrollBar = nullptr;
	ushort activateCommand = 0;
	std::string windowId;
	int controlId = 0;
	int selectedIndex = 0;
	int scrollOffset = 0;
};

class MRMacroUiTableView final : public TView {
  public:
	MRMacroUiTableView(const TRect &bounds, TScrollBar *ownerScrollBar, std::vector<std::string> values, ushort command, std::string ownerWindowId, int ownerControlId) : TView(bounds), scrollBar(ownerScrollBar), activateCommand(command), windowId(std::move(ownerWindowId)), controlId(ownerControlId) {
		options |= ofSelectable;
		eventMask |= evMouseDown | evMouseWheel | evKeyDown | evBroadcast;
		setItems(std::move(values), 1);
	}

	void draw() override {
		const TColorAttr normal = getColor(1);
		const TColorAttr heading = getColor(2);
		const TColorAttr selected = getColor(3);

		updateScrollBar();
		if (size.y > 0) drawHeader(heading);
		int row = 1;
		for (; row < size.y; ++row) {
			const int itemIndex = scrollOffset + row - 1;

			if (itemIndex < 0 || static_cast<std::size_t>(itemIndex) >= rows.size()) break;
			drawCells(static_cast<short>(row), rows[static_cast<std::size_t>(itemIndex)].cells, itemIndex == selectedIndex ? selected : normal);
		}
		for (; row < size.y; ++row) drawBlankRow(static_cast<short>(row), normal);
	}

	void handleEvent(TEvent &event) override {
		if (event.what == evMouseDown && containsMouse(event)) {
			const TPoint point = makeLocal(event.mouse.where);
			const int itemIndex = scrollOffset + point.y - 1;

			if (point.y > 0 && itemIndex >= 0 && static_cast<std::size_t>(itemIndex) < rows.size()) {
				selectedIndex = itemIndex;
				storeSelection();
				drawView();
				if ((event.mouse.eventFlags & meDoubleClick) != 0) sendMacroUiActivationCommand(this, activateCommand);
			}
			clearEvent(event);
			return;
		}
		if (event.what == evMouseWheel && containsMouse(event)) {
			setScrollOffset(scrollOffset + (event.mouse.wheel == mwUp || event.mouse.wheel == mwLeft ? -1 : 1));
			clearEvent(event);
			return;
		}
		if (event.what == evKeyDown) {
			const ushort key = ctrlToArrow(event.keyDown.keyCode);

			if (moveSelection(key)) {
				clearEvent(event);
				return;
			}
			if (key == kbEnter) {
				sendMacroUiActivationCommand(this, activateCommand);
				clearEvent(event);
				return;
			}
		}
		if (event.what == evBroadcast && event.message.command == cmScrollBarChanged && event.message.infoPtr == scrollBar) {
			setScrollOffset(scrollBar != nullptr ? scrollBar->value : 0);
			clearEvent(event);
			return;
		}
		TView::handleEvent(event);
	}

	void setItems(std::vector<std::string> values, int start) {
		if (!parseTableItems(values, columns, &rows)) {
			columns.clear();
			rows.clear();
		}
		selectedIndex = selectedIndexFromState();
		if (selectedIndex < 0) selectedIndex = rows.empty() ? 0 : std::clamp(start, 1, static_cast<int>(rows.size())) - 1;
		ensureSelectedVisible();
		storeSelection();
		drawView();
	}

	void refreshItems(std::vector<std::string> values) {
		const std::string savedRowId = selectedText();
		const int savedScrollOffset = scrollOffset;

		if (!parseTableItems(values, columns, &rows)) {
			columns.clear();
			rows.clear();
		}
		selectedIndex = selectedIndexFromState();
		if (selectedIndex < 0) selectedIndex = rowIndexForId(savedRowId);
		if (selectedIndex < 0) selectedIndex = rows.empty() ? 0 : std::min(savedScrollOffset, static_cast<int>(rows.size()) - 1);
		scrollOffset = std::max(0, std::min(savedScrollOffset, maxScrollOffset()));
		ensureSelectedVisible();
		storeSelection();
		drawView();
	}

	int selectedIndexValue() const noexcept {
		return rows.empty() ? 0 : selectedIndex + 1;
	}

	std::string selectedText() const {
		return selectedIndex >= 0 && static_cast<std::size_t>(selectedIndex) < rows.size() ? rows[static_cast<std::size_t>(selectedIndex)].id : std::string();
	}

  private:
	void drawBlankRow(short row, TColorAttr attr) {
		TDrawBuffer buffer;

		buffer.moveChar(0, ' ', attr, size.x);
		writeLine(0, row, size.x, 1, buffer);
	}

	void drawHeader(TColorAttr attr) {
		TDrawBuffer buffer;
		int column = 0;

		buffer.moveChar(0, ' ', attr, size.x);
		for (std::size_t index = 0; index < columns.size() && column < size.x; ++index) {
			const int width = std::min(columns[index].width, static_cast<int>(size.x) - column);

			buffer.moveStr(static_cast<ushort>(column), columns[index].title.c_str(), attr, static_cast<ushort>(width));
			column += columns[index].width;
			if (column < size.x) buffer.moveChar(static_cast<ushort>(column++), '|', attr, 1);
		}
		writeLine(0, 0, size.x, 1, buffer);
	}

	void drawCells(short row, const std::vector<std::string> &cells, TColorAttr attr) {
		TDrawBuffer buffer;
		int column = 0;

		buffer.moveChar(0, ' ', attr, size.x);
		for (std::size_t index = 0; index < columns.size() && index < cells.size() && column < size.x; ++index) {
			const int width = std::min(columns[index].width, static_cast<int>(size.x) - column);

			buffer.moveStr(static_cast<ushort>(column), cells[index].c_str(), attr, static_cast<ushort>(width));
			column += columns[index].width;
			if (column < size.x) buffer.moveChar(static_cast<ushort>(column++), '|', attr, 1);
		}
		writeLine(0, row, size.x, 1, buffer);
	}

	bool moveSelection(ushort key) {
		if (rows.empty()) return false;
		const int oldIndex = selectedIndex;

		switch (key) {
			case kbUp:
				selectedIndex = std::max(0, selectedIndex - 1);
				break;
			case kbDown:
				selectedIndex = std::min(static_cast<int>(rows.size()) - 1, selectedIndex + 1);
				break;
			case kbHome:
				selectedIndex = 0;
				break;
			case kbEnd:
				selectedIndex = static_cast<int>(rows.size()) - 1;
				break;
			case kbPgUp:
				selectedIndex = std::max(0, selectedIndex - visibleRows());
				break;
			case kbPgDn:
				selectedIndex = std::min(static_cast<int>(rows.size()) - 1, selectedIndex + visibleRows());
				break;
			default:
				return false;
		}
		ensureSelectedVisible();
		storeSelection();
		if (selectedIndex != oldIndex) drawView();
		return true;
	}

	int rowIndexForId(const std::string &id) const {
		for (std::size_t index = 0; index < rows.size(); ++index)
			if (rows[index].id == id) return static_cast<int>(index);
		return -1;
	}

	int selectedIndexFromState() const {
		std::string rowId;

		if (windowId.empty() || !mrvmReadModelessWindowTableSelection(windowId, controlId, rowId)) return -1;
		return rowIndexForId(rowId);
	}

	void storeSelection() const {
		if (windowId.empty()) return;
		const std::string id = selectedText();
		if (!id.empty()) mrvmStoreModelessWindowTableSelection(windowId, controlId, id);
	}

	int visibleRows() const noexcept {
		return std::max(1, static_cast<int>(size.y) - 1);
	}

	int maxScrollOffset() const noexcept {
		return std::max(0, static_cast<int>(rows.size()) - visibleRows());
	}

	void setScrollOffset(int value) {
		const int clamped = std::max(0, std::min(value, maxScrollOffset()));

		if (clamped == scrollOffset) return;
		scrollOffset = clamped;
		updateScrollBar();
		drawView();
	}

	void updateScrollBar() {
		if (scrollBar == nullptr) return;
		if (maxScrollOffset() == 0) {
			scrollBar->hide();
			return;
		}
		scrollBar->show();
		scrollBar->setParams(scrollOffset, 0, maxScrollOffset(), visibleRows(), 1);
	}

	void ensureSelectedVisible() {
		if (rows.empty()) {
			scrollOffset = 0;
			return;
		}
		if (selectedIndex < scrollOffset) scrollOffset = selectedIndex;
		else if (selectedIndex >= scrollOffset + visibleRows())
			scrollOffset = selectedIndex - visibleRows() + 1;
		scrollOffset = std::max(0, std::min(scrollOffset, maxScrollOffset()));
		updateScrollBar();
	}

	std::vector<MacroUiTableColumn> columns;
	std::vector<MacroUiTableRow> rows;
	TScrollBar *scrollBar = nullptr;
	ushort activateCommand = 0;
	std::string windowId;
	int controlId = 0;
	int selectedIndex = 0;
	int scrollOffset = 0;
};

} // namespace

std::string macroUiTreeNodeItem(const std::string &nodeId, const std::string &parentId, const std::string &text, bool expanded) {
	return std::string("TREE\t") + nodeId + "\t" + parentId + "\t" + text + "\t" + (expanded ? "1" : "0");
}

bool macroUiTreeItemsValid(const std::vector<std::string> &values) {
	return parseTreeItems(values, nullptr);
}

TView *createMacroUiTreeView(const TRect &bounds, TScrollBar *scrollBar, std::vector<std::string> values, unsigned short command, const std::string &windowId, int controlId) {
	return new MRMacroUiTreeView(bounds, scrollBar, std::move(values), static_cast<ushort>(command), windowId, controlId);
}

void setMacroUiTreeItems(TView *view, std::vector<std::string> values, int start) {
	MRMacroUiTreeView *treeView = dynamic_cast<MRMacroUiTreeView *>(view);

	if (treeView != nullptr) treeView->setItems(std::move(values), start);
}

void refreshMacroUiTreeItems(TView *view, std::vector<std::string> values) {
	MRMacroUiTreeView *treeView = dynamic_cast<MRMacroUiTreeView *>(view);

	if (treeView != nullptr) treeView->refreshItems(std::move(values));
}

int macroUiTreeSelectedIndex(const TView *view) {
	const MRMacroUiTreeView *treeView = dynamic_cast<const MRMacroUiTreeView *>(view);

	return treeView != nullptr ? treeView->selectedIndexValue() : 0;
}

std::string macroUiTreeSelectedText(const TView *view) {
	const MRMacroUiTreeView *treeView = dynamic_cast<const MRMacroUiTreeView *>(view);

	return treeView != nullptr ? treeView->selectedText() : std::string();
}

std::string macroUiTableColumnItem(const std::string &title, int width) {
	return std::string("TABLE_COLUMN\t") + title + "\t" + std::to_string(width);
}

std::string macroUiTableRowItem(const std::string &rowId, const std::string &cells) {
	return std::string("TABLE_ROW\t") + rowId + "\t" + cells;
}

bool macroUiTableItemsValid(const std::vector<std::string> &values) {
	std::vector<MacroUiTableColumn> columns;

	return parseTableItems(values, columns, nullptr);
}

TView *createMacroUiTableView(const TRect &bounds, TScrollBar *scrollBar, std::vector<std::string> values, unsigned short command, const std::string &windowId, int controlId) {
	return new MRMacroUiTableView(bounds, scrollBar, std::move(values), static_cast<ushort>(command), windowId, controlId);
}

void setMacroUiTableItems(TView *view, std::vector<std::string> values, int start) {
	MRMacroUiTableView *tableView = dynamic_cast<MRMacroUiTableView *>(view);

	if (tableView != nullptr) tableView->setItems(std::move(values), start);
}

void refreshMacroUiTableItems(TView *view, std::vector<std::string> values) {
	MRMacroUiTableView *tableView = dynamic_cast<MRMacroUiTableView *>(view);

	if (tableView != nullptr) tableView->refreshItems(std::move(values));
}

int macroUiTableSelectedIndex(const TView *view) {
	const MRMacroUiTableView *tableView = dynamic_cast<const MRMacroUiTableView *>(view);

	return tableView != nullptr ? tableView->selectedIndexValue() : 0;
}

std::string macroUiTableSelectedText(const TView *view) {
	const MRMacroUiTableView *tableView = dynamic_cast<const MRMacroUiTableView *>(view);

	return tableView != nullptr ? tableView->selectedText() : std::string();
}
