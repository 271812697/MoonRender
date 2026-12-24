#include "editor/UI/TaskPanel/CheckShapeTaskDialog.h"

#include "editor/Language.h"
#include "editor/UI/PropertyPanel/Collapsiblegroupboxwidget.h"
#include "editor/UI/TreeViewPanel/TopologyIcons.h"
#include "core/log.h"
#include "GeometryCheck.h"
#include "Widgets/BoolProperty.h"
#include "Widgets/PropertyComponent.h"

#include <TopExp.hxx>
#include <TopTools_IndexedMapOfShape.hxx>

#include <algorithm>
#include <QApplication>
#include <QCursor>
#include <QIcon>
#include <QLabel>
#include <QLayoutItem>
#include <QTabWidget>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>

#include <map>
#include <utility>
#include <vector>

namespace MOON
{
	namespace
	{
		QString CheckModeText(const Part::ShapeCheckOptions& p_options)
		{
			if (p_options.exact) {
				return Language::Pick(
					QStringLiteral("拓扑 + 几何 + 精确边容差"),
					QStringLiteral("Topology + geometry + exact edge tolerances"));
			}
			if (p_options.checkGeometry) {
				return Language::Pick(
					QStringLiteral("拓扑 + 几何"), QStringLiteral("Topology + geometry"));
			}
			return Language::Pick(QStringLiteral("仅拓扑"), QStringLiteral("Topology only"));
		}

		QString SubShapeTypeName(TopAbs_ShapeEnum p_type)
		{
			switch (p_type) {
			case TopAbs_COMPOUND: return QStringLiteral("Compound");
			case TopAbs_COMPSOLID: return QStringLiteral("Compound Solid");
			case TopAbs_SOLID: return QStringLiteral("Solid");
			case TopAbs_SHELL: return QStringLiteral("Shell");
			case TopAbs_FACE: return QStringLiteral("Face");
			case TopAbs_WIRE: return QStringLiteral("Wire");
			case TopAbs_EDGE: return QStringLiteral("Edge");
			case TopAbs_VERTEX: return QStringLiteral("Vertex");
			default: return QStringLiteral("Shape");
			}
		}

		QString SubShapeLabel(int p_index, const TopTools_IndexedMapOfShape& p_subShapes)
		{
			if (p_index > 0 && p_index <= p_subShapes.Extent()) {
				return QStringLiteral("%1 #%2")
					.arg(SubShapeTypeName(p_subShapes.FindKey(p_index).ShapeType()))
					.arg(p_index);
			}
			return QStringLiteral("#%1").arg(p_index);
		}

		QTreeWidget* CreateIssueTree(QWidget* p_parent)
		{
			auto* tree = new QTreeWidget(p_parent);
			tree->setColumnCount(1);
			tree->setHeaderHidden(true);
			tree->setRootIsDecorated(true);
			tree->setUniformRowHeights(true);
			tree->setSelectionBehavior(QAbstractItemView::SelectRows);
			tree->setSelectionMode(QAbstractItemView::SingleSelection);
			tree->setIconSize(QSize(16, 16));
			tree->setMinimumHeight(220);
			// The same branch arrows and item selection colours as TreeViewPanel's scene tree.
			tree->setStyleSheet(QStringLiteral(R"(
				QTreeView::item {
					height: 20px;
					padding-left: 4px;
				}
				QTreeView::item:hover {
					background-color: #cfe2f5;
					color: #202020;
				}
				QTreeView::item:selected {
					background-color: #7ab2e8;
					color: white;
				}
				QTreeView::branch {
					background: transparent;
				}
				QTreeView::branch:has-siblings:!adjoins-item,
				QTreeView::branch:has-siblings:adjoins-item,
				QTreeView::branch:!has-children:!has-siblings:adjoins-item {
					border-image: none;
				}
				QTreeView::branch:has-children:!has-siblings:closed,
				QTreeView::branch:closed:has-children:has-siblings {
					border-image: none;
					image: url(:/widgets/icons/arrow_right.svg);
				}
				QTreeView::branch:open:has-children:!has-siblings,
				QTreeView::branch:open:has-children:has-siblings {
					border-image: none;
					image: url(:/widgets/icons/arrow_down.svg);
				}
			)"));
			return tree;
		}

		QIcon ShapeIcon(TopAbs_ShapeEnum p_type)
		{
			return TopologyIcons::ForShapeType(p_type);
		}

		QIcon ShapeIcon(int p_index, const TopTools_IndexedMapOfShape& p_subShapes)
		{
			if (p_index > 0 && p_index <= p_subShapes.Extent()) {
				return ShapeIcon(p_subShapes.FindKey(p_index).ShapeType());
			}
			return TopologyIcons::Face();
		}

		QIcon ShapeGroupIcon(TopAbs_ShapeEnum p_type)
		{
			switch (p_type) {
			case TopAbs_FACE: return TopologyIcons::Faces();
			case TopAbs_EDGE: return TopologyIcons::Edges();
			case TopAbs_VERTEX: return TopologyIcons::Vertices();
			default: return TopologyIcons::ForShapeType(p_type);
			}
		}

		class WaitCursor
		{
		public:
			WaitCursor()
			{
				QApplication::setOverrideCursor(Qt::WaitCursor);
			}
			~WaitCursor()
			{
				QApplication::restoreOverrideCursor();
			}
			WaitCursor(const WaitCursor&) = delete;
			WaitCursor& operator=(const WaitCursor&) = delete;
		};
	}

	CheckShapeTaskDialog::CheckShapeTaskDialog(
		QString p_objectName, Part::TopoShape p_shape, QWidget* p_parent)
		: ParamTaskDialog(p_parent)
		, m_objectName(std::move(p_objectName))
		, m_shape(std::move(p_shape))
	{
		auto* objectLabel = new QLabel(
			Language::Pick(QStringLiteral("对象："), QStringLiteral("Object: ")) + m_objectName, this);
		objectLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
		mainLayout()->addWidget(objectLabel);

		PropertyComponent* group = addGroupParam(QStringLiteral("Check Shape"));
		addParam(new BoolProperty(QStringLiteral("Check also geometry"), group,
			BoolProperty::Style::InviwoRect));
		addParam(new BoolProperty(QStringLiteral("Exact check of edge tolerances"), group,
			BoolProperty::Style::InviwoRect));

		buildUi();

		m_resultContainer = new QWidget(this);
		m_resultLayout = new QVBoxLayout(m_resultContainer);
		m_resultLayout->setContentsMargins(0, 0, 0, 0);
		m_resultLayout->setSpacing(4);
		if (!m_comps.empty()) {
			m_comps.front().first->addSubWidget(m_resultContainer);
		}
		else {
			mainLayout()->addWidget(m_resultContainer, 1);
		}

		RunCheck();
	}

	QVariant CheckShapeTaskDialog::getParamValue(const QString& p_propertyName)
	{
		if (p_propertyName == QStringLiteral("Check Shape:Check also geometry")) {
			return m_checkGeometryValue;
		}
		if (p_propertyName == QStringLiteral("Check Shape:Exact check of edge tolerances")) {
			return m_exactValue;
		}
		return QVariant();
	}

	void CheckShapeTaskDialog::setParamValue(const QString& p_propertyName, const QVariant& p_value)
	{
		if (p_propertyName == QStringLiteral("Check Shape:Check also geometry")) {
			m_checkGeometryValue = p_value.toBool();
		}
		else if (p_propertyName == QStringLiteral("Check Shape:Exact check of edge tolerances")) {
			m_exactValue = p_value.toBool();
		}
		else {
			return;
		}
		// During buildUi() the widgets initialize through this path before the result area exists.
		if (m_resultLayout != nullptr) {
			RunCheck();
		}
	}

	void CheckShapeTaskDialog::clickOk()
	{
		// The report is already current: the toggles and the initial construction run the check.
	}

	void CheckShapeTaskDialog::clickApply()
	{
		RunCheck();
	}

	void CheckShapeTaskDialog::clickCancel()
	{
	}

	void CheckShapeTaskDialog::RunCheck()
	{
		emit subShapeSelected(-1);
		Part::ShapeCheckOptions options;
		options.checkGeometry = m_checkGeometryValue;
		options.exact = m_exactValue;

		Part::ShapeCheckResult result;
		{
			WaitCursor waitCursor;
			result = Part::CheckShape(m_shape, options);
		}
		QVector<int> errorIndices;
		for (const Part::ShapeCheckError& error : result.errors) {
			for (const int index : error.subShapeIndices) {
				if (!errorIndices.contains(index)) {
					errorIndices.push_back(index);
				}
			}
		}
		m_errorSubShapeIndices = std::move(errorIndices);
		PopulateResult(result, options);
		emit errorSubShapesChanged(m_errorSubShapeIndices);
		CORE_INFO("[GeometryCleanup] Check Shape: valid={}, errorTypes={}, topology={}, geometry={}, exact={}",
			result.valid, result.errors.size(), !options.checkGeometry && !options.exact,
			options.checkGeometry || options.exact, options.exact);
	}

	void CheckShapeTaskDialog::ClearResult()
	{
		if (m_resultLayout == nullptr) {
			return;
		}
		while (QLayoutItem* item = m_resultLayout->takeAt(0)) {
			if (QWidget* widget = item->widget()) {
				widget->hide();
				widget->deleteLater();
			}
			delete item;
		}
	}

	void CheckShapeTaskDialog::PopulateResult(
		const Part::ShapeCheckResult& p_result,
		const Part::ShapeCheckOptions& p_options)
	{
		ClearResult();
		if (m_resultLayout == nullptr) {
			return;
		}

		auto* modeLabel = new QLabel(
			Language::Pick(QStringLiteral("检查模式："), QStringLiteral("Check mode: "))
				+ CheckModeText(p_options), m_resultContainer);
		modeLabel->setWordWrap(true);
		m_resultLayout->addWidget(modeLabel);

		if (!p_result.fatalError.empty()) {
			auto* fatalLabel = new QLabel(
				Language::Pick(QStringLiteral("检查未能完成：\n"), QStringLiteral("The check could not be completed:\n"))
					+ QString::fromStdString(p_result.fatalError), m_resultContainer);
			fatalLabel->setWordWrap(true);
			m_resultLayout->addWidget(fatalLabel);
			return;
		}
		if (p_result.valid) {
			auto* validLabel = new QLabel(QStringLiteral("This shape seems to be valid"), m_resultContainer);
			validLabel->setWordWrap(true);
			m_resultLayout->addWidget(validLabel);
			return;
		}

		auto* summaryLabel = new QLabel(
			Language::Pick(QStringLiteral("该形状存在问题："), QStringLiteral("This shape has errors:")),
			m_resultContainer);
		m_resultLayout->addWidget(summaryLabel);

		TopTools_IndexedMapOfShape subShapes;
		TopExp::MapShapes(m_shape.getShape(), subShapes);

		auto* tabs = new QTabWidget(m_resultContainer);
		tabs->setDocumentMode(true);
		const std::string objectName = m_objectName.toStdString();
		const auto connectTree = [this, objectName](QTreeWidget* p_tree) {
			QObject::connect(p_tree, &QTreeWidget::itemSelectionChanged, this, [this, p_tree, objectName]() {
				const QList<QTreeWidgetItem*> selected = p_tree->selectedItems();
				if (selected.isEmpty()) {
					return;
				}
				QTreeWidgetItem* item = selected.front();
				bool hasIndex = false;
				const int index = item->data(0, Qt::UserRole).toInt(&hasIndex);
				if (!hasIndex) {
					return;
				}
				CORE_INFO("[GeometryCleanup] Check Shape result selected: '{}' sub-shape #{}",
					objectName, index);
				emit subShapeSelected(index);
			});
		};

		// Tab 1: a tree per BRepCheck status; shape rows are selectable child items.
		auto* byTypePage = new QWidget(tabs);
		auto* byTypeLayout = new QVBoxLayout(byTypePage);
		byTypeLayout->setContentsMargins(4, 4, 4, 4);
		auto* byTypeTree = CreateIssueTree(byTypePage);
		for (const Part::ShapeCheckError& error : p_result.errors) {
			const int count = static_cast<int>(error.subShapeIndices.size());
			auto* typeItem = new QTreeWidgetItem(byTypeTree, QStringList{
				QStringLiteral("%1 (%2)")
					.arg(QString::fromStdString(Part::ShapeCheckStatusName(error.status)))
					.arg(count) });
			typeItem->setFlags(typeItem->flags() & ~Qt::ItemIsSelectable);
			typeItem->setIcon(0, QIcon(QStringLiteral(":/widgets/icons/CheckError.png")));
			for (const int index : error.subShapeIndices) {
				auto* shapeItem = new QTreeWidgetItem(typeItem, QStringList{ SubShapeLabel(index, subShapes) });
				shapeItem->setData(0, Qt::UserRole, index);
				shapeItem->setIcon(0, ShapeIcon(index, subShapes));
				shapeItem->setToolTip(0, Language::Pick(
					QStringLiteral("TopExp::MapShapes 索引：%1"),
					QStringLiteral("TopExp::MapShapes index: %1")).arg(index));
			}
			typeItem->setExpanded(true);
		}
		byTypeLayout->addWidget(byTypeTree);
		connectTree(byTypeTree);
		tabs->addTab(byTypePage,
			Language::Pick(QStringLiteral("按错误类型"), QStringLiteral("By Error Type")));

		// Tab 2: invert the same result. Non-selectable type parents (Face / Vertex / Edge ...)
		// hold the selectable shape rows; each shape's non-selectable children are its statuses.
		std::map<int, std::vector<BRepCheck_Status>> byShape;
		for (const Part::ShapeCheckError& error : p_result.errors) {
			for (const int index : error.subShapeIndices) {
				byShape[index].push_back(error.status);
			}
		}
		auto* byShapePage = new QWidget(tabs);
		auto* byShapeLayout = new QVBoxLayout(byShapePage);
		byShapeLayout->setContentsMargins(4, 4, 4, 4);
		auto* byShapeTree = CreateIssueTree(byShapePage);
		std::map<TopAbs_ShapeEnum, std::vector<int>> shapeIndicesByType;
		for (const auto& entry : byShape) {
			const int index = entry.first;
			shapeIndicesByType[subShapes.FindKey(index).ShapeType()].push_back(index);
		}
		const std::vector<TopAbs_ShapeEnum> typeOrder = {
			TopAbs_FACE, TopAbs_VERTEX, TopAbs_EDGE, TopAbs_SOLID, TopAbs_SHELL,
			TopAbs_WIRE, TopAbs_COMPOUND, TopAbs_COMPSOLID };
		const auto addTypeGroup = [&](TopAbs_ShapeEnum p_type) {
			const auto found = shapeIndicesByType.find(p_type);
			if (found == shapeIndicesByType.end() || found->second.empty()) {
				return;
			}
			auto* typeItem = new QTreeWidgetItem(byShapeTree, QStringList{
				QStringLiteral("%1 (%2)")
					.arg(SubShapeTypeName(p_type))
					.arg(static_cast<int>(found->second.size())) });
			typeItem->setFlags(typeItem->flags() & ~Qt::ItemIsSelectable);
			typeItem->setIcon(0, ShapeGroupIcon(p_type));
			for (const int index : found->second) {
				const auto& statuses = byShape[index];
				auto* shapeItem = new QTreeWidgetItem(typeItem, QStringList{
					QStringLiteral("%1 (%2)")
						.arg(SubShapeLabel(index, subShapes))
						.arg(static_cast<int>(statuses.size())) });
				shapeItem->setData(0, Qt::UserRole, index);
				shapeItem->setIcon(0, ShapeIcon(index, subShapes));
				shapeItem->setToolTip(0, Language::Pick(
					QStringLiteral("TopExp::MapShapes 索引：%1"),
					QStringLiteral("TopExp::MapShapes index: %1")).arg(index));
				for (const BRepCheck_Status status : statuses) {
					auto* statusItem = new QTreeWidgetItem(shapeItem, QStringList{
						QString::fromStdString(Part::ShapeCheckStatusName(status)) });
					statusItem->setFlags(statusItem->flags() & ~Qt::ItemIsSelectable);
					statusItem->setIcon(0, QIcon(QStringLiteral(":/widgets/icons/CheckError.png")));
				}
				shapeItem->setExpanded(true);
			}
			typeItem->setExpanded(true);
		};
		for (const TopAbs_ShapeEnum type : typeOrder) {
			addTypeGroup(type);
		}
		for (const auto& entry : shapeIndicesByType) {
			if (std::find(typeOrder.begin(), typeOrder.end(), entry.first) == typeOrder.end()) {
				addTypeGroup(entry.first);
			}
		}
		byShapeLayout->addWidget(byShapeTree);
		connectTree(byShapeTree);
		tabs->addTab(byShapePage,
			Language::Pick(QStringLiteral("按形状"), QStringLiteral("By Shape")));

		m_resultLayout->addWidget(tabs);
	}
}
