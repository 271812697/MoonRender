#include "editor/UI/TopologyStructureDialog.h"

#include "editor/Language.h"
#include "editor/Theme.h"
#include "editor/UI/TreeViewPanel/TopologyIcons.h"

#include <QFont>
#include <QFontMetrics>
#include <QFormLayout>
#include <QFrame>
#include <QGraphicsItem>
#include <QGraphicsPathItem>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QShowEvent>
#include <QScrollBar>
#include <QSplitter>
#include <QStyle>
#include <QStyleOptionGraphicsItem>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>
#include <vector>

namespace MOON
{
	namespace
	{
		constexpr qreal kNodeWidth = 148.0;
		constexpr qreal kNodeHeight = 40.0;
		constexpr qreal kColumnGap = 100.0;
		constexpr qreal kRowGap = 12.0;
		constexpr qreal kLeft = 32.0;
		constexpr qreal kTop = 24.0;
		constexpr qreal kBottom = 24.0;

		QString TypeName(TopAbs_ShapeEnum p_type)
		{
			switch (p_type) {
			case TopAbs_COMPOUND: return QStringLiteral("Compound");
			case TopAbs_COMPSOLID: return QStringLiteral("CompSolid");
			case TopAbs_SOLID: return QStringLiteral("Solid");
			case TopAbs_SHELL: return QStringLiteral("Shell");
			case TopAbs_FACE: return QStringLiteral("Face");
			case TopAbs_WIRE: return QStringLiteral("Wire");
			case TopAbs_EDGE: return QStringLiteral("Edge");
			case TopAbs_VERTEX: return QStringLiteral("Vertex");
			default: return QStringLiteral("Shape");
			}
		}

		QString OrientationText(TopAbs_Orientation p_orientation)
		{
			switch (p_orientation) {
			case TopAbs_FORWARD:
				return Language::Pick(
					QStringLiteral("正向 (TopAbs_FORWARD)"),
					QStringLiteral("Forward (TopAbs_FORWARD)"));
			case TopAbs_REVERSED:
				return Language::Pick(
					QStringLiteral("反向 (TopAbs_REVERSED)"),
					QStringLiteral("Reversed (TopAbs_REVERSED)"));
			case TopAbs_INTERNAL:
				return Language::Pick(
					QStringLiteral("内部 (TopAbs_INTERNAL)"),
					QStringLiteral("Internal (TopAbs_INTERNAL)"));
			case TopAbs_EXTERNAL:
				return Language::Pick(
					QStringLiteral("外部 (TopAbs_EXTERNAL)"),
					QStringLiteral("External (TopAbs_EXTERNAL)"));
			}
			return QStringLiteral("—");
		}

		QColor TypeColor(TopAbs_ShapeEnum p_type)
		{
			switch (p_type) {
			case TopAbs_COMPOUND: return QColor(154, 168, 184);
			case TopAbs_COMPSOLID: return QColor(143, 124, 232);
			case TopAbs_SOLID: return QColor(79, 156, 240);
			case TopAbs_SHELL: return QColor(70, 183, 196);
			case TopAbs_FACE: return QColor(242, 181, 68);
			case TopAbs_WIRE: return QColor(121, 184, 255);
			case TopAbs_EDGE: return QColor(102, 217, 163);
			case TopAbs_VERTEX: return QColor(255, 184, 77);
			default: return QColor(154, 168, 184);
			}
		}

		QString TypeIndexLabel(TopAbs_ShapeEnum p_type, int p_index)
		{
			return QStringLiteral("%1 #%2").arg(TypeName(p_type)).arg(p_index);
		}

		QFont NodeTitleFont()
		{
			QFont font;
			font.setBold(true);
			font.setPointSizeF(9.5);
			return font;
		}

		QString RepresentationDisplayName(const Part::ShapeStructureNode& p_node)
		{
			QString type = QString::fromStdString(p_node.typeName);
			if (type.isEmpty()) {
				type = p_node.kind == Part::ShapeStructureNodeKind::PointRepresentation
					? QStringLiteral("BRep_PointRepresentation")
					: QStringLiteral("BRep_CurveRepresentation");
			}
			return QStringLiteral("%1 #%2").arg(type).arg(p_node.index);
		}

		QString NodeTitle(const Part::ShapeStructureNode& p_node)
		{
			switch (p_node.kind) {
			case Part::ShapeStructureNodeKind::TopoDS:
				return QStringLiteral("#%1").arg(p_node.index);
			case Part::ShapeStructureNodeKind::BRepTEdge:
				return QStringLiteral("BRep_TEdge");
			case Part::ShapeStructureNodeKind::BRepTVertex:
				return QStringLiteral("BRep_TVertex");
			case Part::ShapeStructureNodeKind::BRepTFace:
				return QStringLiteral("BRep_TFace");
			case Part::ShapeStructureNodeKind::GeomSurface:
				return QString::fromStdString(p_node.typeName).isEmpty()
					? QStringLiteral("Geom_Surface")
					: QString::fromStdString(p_node.typeName);
			case Part::ShapeStructureNodeKind::CurveRepresentation:
			case Part::ShapeStructureNodeKind::PointRepresentation:
				return RepresentationDisplayName(p_node);
			}
			return {};
		}

		QString NodeDisplayName(const Part::ShapeStructureNode& p_node)
		{
			if (p_node.kind == Part::ShapeStructureNodeKind::TopoDS) {
				return TypeIndexLabel(p_node.type, p_node.index);
			}
			return NodeTitle(p_node);
		}

		QString NodeTypeText(const Part::ShapeStructureNode& p_node)
		{
			switch (p_node.kind) {
			case Part::ShapeStructureNodeKind::TopoDS:
				return TypeName(p_node.type);
			case Part::ShapeStructureNodeKind::BRepTEdge:
				return QStringLiteral("BRep_TEdge");
			case Part::ShapeStructureNodeKind::BRepTVertex:
				return QStringLiteral("BRep_TVertex");
			case Part::ShapeStructureNodeKind::BRepTFace:
				return QStringLiteral("BRep_TFace");
			case Part::ShapeStructureNodeKind::GeomSurface:
				return QString::fromStdString(p_node.typeName).isEmpty()
					? QStringLiteral("Geom_Surface")
					: QString::fromStdString(p_node.typeName);
			case Part::ShapeStructureNodeKind::CurveRepresentation:
			case Part::ShapeStructureNodeKind::PointRepresentation:
				return QString::fromStdString(p_node.typeName);
			}
			return {};
		}

		QIcon NodeIcon(const Part::ShapeStructureNode& p_node)
		{
			switch (p_node.kind) {
			case Part::ShapeStructureNodeKind::TopoDS:
				return TopologyIcons::ForShapeType(p_node.type);
			case Part::ShapeStructureNodeKind::BRepTEdge:
				return TopologyIcons::Edge();
			case Part::ShapeStructureNodeKind::BRepTVertex:
				return TopologyIcons::Vertex();
			case Part::ShapeStructureNodeKind::BRepTFace:
				return TopologyIcons::Face();
			case Part::ShapeStructureNodeKind::CurveRepresentation:
				return TopologyIcons::Edges();
			case Part::ShapeStructureNodeKind::PointRepresentation:
				return TopologyIcons::Vertices();
			case Part::ShapeStructureNodeKind::GeomSurface:
				return TopologyIcons::Faces();
			}
			return {};
		}

		QColor NodeColor(const Part::ShapeStructureNode& p_node)
		{
			switch (p_node.kind) {
			case Part::ShapeStructureNodeKind::TopoDS:
				return TypeColor(p_node.type);
			case Part::ShapeStructureNodeKind::BRepTEdge:
				return QColor(102, 217, 163);
			case Part::ShapeStructureNodeKind::BRepTVertex:
				return QColor(255, 184, 77);
			case Part::ShapeStructureNodeKind::BRepTFace:
				return QColor(242, 181, 68);
			case Part::ShapeStructureNodeKind::CurveRepresentation:
				return QColor(121, 184, 255);
			case Part::ShapeStructureNodeKind::PointRepresentation:
				return QColor(242, 181, 68);
			case Part::ShapeStructureNodeKind::GeomSurface:
				return QColor(177, 140, 250);
			}
			return QColor(154, 168, 184);
		}

		struct NodeVisual
		{
			QString title;
			QString fullLabel;
			QIcon icon;
			QColor color;
			qreal width = kNodeWidth;
		};

		NodeVisual MakeNodeVisual(const Part::ShapeStructureNode& p_node)
		{
			NodeVisual visual;
			visual.title = NodeTitle(p_node);
			visual.fullLabel = NodeDisplayName(p_node);
			visual.icon = NodeIcon(p_node);
			visual.color = NodeColor(p_node);
			const QFontMetricsF metrics(NodeTitleFont());
			visual.width = std::max<qreal>(
				kNodeWidth, std::ceil(metrics.horizontalAdvance(visual.title)) + 42.0 + 52.0);
			return visual;
		}

		QString FormatNeighbours(const QStringList& p_names)
		{
			if (p_names.isEmpty()) {
				return QStringLiteral("—");
			}
			constexpr int kMaxShown = 8;
			if (p_names.size() <= kMaxShown) {
				return p_names.join(QStringLiteral(", "));
			}
			return p_names.mid(0, kMaxShown).join(QStringLiteral(", "))
				+ QStringLiteral(" … (+%1)").arg(p_names.size() - kMaxShown);
		}

		class TopologyNodeItem final : public QGraphicsItem
		{
		public:
			TopologyNodeItem(
				int p_treeNode,
				TopAbs_ShapeEnum p_type,
				int p_index,
				NodeVisual p_visual,
				bool p_hasParent,
				bool p_hasChildren)
				: m_treeNode(p_treeNode)
				, m_type(p_type)
				, m_index(p_index)
				, m_title(std::move(p_visual.title))
				, m_fullLabel(std::move(p_visual.fullLabel))
				, m_icon(std::move(p_visual.icon))
				, m_typeColor(p_visual.color)
				, m_width(p_visual.width)
				, m_hasParent(p_hasParent)
				, m_hasChildren(p_hasChildren)
			{
				setFlag(ItemIsSelectable, true);
				setAcceptHoverEvents(true);
				setCursor(Qt::PointingHandCursor);
				setToolTip(QStringLiteral("%1 — %2")
					.arg(m_fullLabel, Language::Pick(QStringLiteral("点击查看属性"),
						QStringLiteral("Click to inspect properties"))));
			}

			TopAbs_ShapeEnum nodeType() const { return m_type; }
			int nodeIndex() const { return m_index; }
			int treeNodeId() const { return m_treeNode; }

			QRectF boundingRect() const override
			{
				return QRectF(0.0, 0.0, m_width, kNodeHeight);
			}

			void paint(
				QPainter* p_painter,
				const QStyleOptionGraphicsItem* p_option,
				QWidget*) override
			{
				const ThemeTokens& tokens = Theme::Tokens();
				const bool selected = isSelected();
				const bool hovered = p_option != nullptr
					&& (p_option->state & QStyle::State_MouseOver) != 0;
				QColor fill = tokens.surface;
				if (hovered && !selected) {
					fill = tokens.header;
				}
				if (selected) {
					fill = tokens.accent;
				}
				const QColor titleColor = selected ? tokens.accentText : tokens.text;
				const QRectF frame = boundingRect().adjusted(0.5, 0.5, -0.5, -0.5);
				p_painter->save();
				p_painter->setRenderHint(QPainter::Antialiasing, true);
				p_painter->setPen(QPen(selected ? tokens.accent : tokens.border, selected ? 1.8 : 1.0));
				p_painter->setBrush(fill);
				p_painter->drawRoundedRect(frame, 7.0, 7.0);

				m_icon.paint(
					p_painter, QRect(12, 9, 22, 22), Qt::AlignCenter,
					selected ? QIcon::Selected : QIcon::Normal,
					selected ? QIcon::On : QIcon::Off);

				p_painter->setFont(NodeTitleFont());
				p_painter->setPen(titleColor);
				p_painter->drawText(
					QRectF(42.0, 0.0, m_width - 70.0, kNodeHeight),
					Qt::AlignVCenter | Qt::AlignLeft, m_title);

				// A compact status LED and the two type-coloured connection ports echo
				// Inviwo's processor nodes.
				p_painter->setPen(QPen(QColor(124, 124, 124), 1.0));
				p_painter->setBrush(QColor(68, 243, 68));
				p_painter->drawEllipse(QPointF(m_width - 14.0, 14.0), 4.0, 4.0);

				const auto drawPort = [&](bool p_visible, qreal p_centerX) {
					if (!p_visible) {
						return;
					}
					const QRectF port(
						p_centerX - 4.0, kNodeHeight / 2.0 - 6.0, 8.0, 12.0);
					p_painter->setPen(QPen(QColor(62, 64, 66), 1.0));
					p_painter->setBrush(m_typeColor);
					p_painter->drawRoundedRect(port, 2.0, 2.0);
				};
				drawPort(m_hasParent, 4.0);
				drawPort(m_hasChildren, m_width - 4.0);
				p_painter->restore();
			}

		private:
			int m_treeNode = -1;
			TopAbs_ShapeEnum m_type = TopAbs_SHAPE;
			int m_index = 0;
			QString m_title;
			QString m_fullLabel;
			QIcon m_icon;
			QColor m_typeColor;
			qreal m_width = kNodeWidth;
			bool m_hasParent = false;
			bool m_hasChildren = false;
		};

		class TopologyStructureView final : public QGraphicsView
		{
		public:
			explicit TopologyStructureView(QGraphicsScene* p_scene, QWidget* p_parent = nullptr)
				: QGraphicsView(p_scene, p_parent)
			{
				setRenderHint(QPainter::Antialiasing, true);
				setRenderHint(QPainter::TextAntialiasing, true);
				setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
				setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
				setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
				setResizeAnchor(QGraphicsView::AnchorViewCenter);
				setDragMode(QGraphicsView::NoDrag);
				setViewportUpdateMode(QGraphicsView::SmartViewportUpdate);
				setFrameShape(QFrame::NoFrame);
				setMouseTracking(true);
				setToolTip(Language::Pick(
					QStringLiteral("鼠标滚轮缩放；按住中键拖拽平移；双击空白处适应窗口"),
					QStringLiteral("Mouse wheel to zoom; middle-button drag to pan; double-click empty space to fit")));
			}

		protected:
			void mousePressEvent(QMouseEvent* p_event) override
			{
				if (p_event->button() == Qt::MiddleButton) {
					m_panning = true;
					m_lastPanPos = p_event->pos();
					setCursor(Qt::ClosedHandCursor);
					p_event->accept();
					return;
				}
				QGraphicsView::mousePressEvent(p_event);
			}

			void mouseMoveEvent(QMouseEvent* p_event) override
			{
				if (m_panning) {
					const QPoint delta = p_event->pos() - m_lastPanPos;
					m_lastPanPos = p_event->pos();
					horizontalScrollBar()->setValue(
						horizontalScrollBar()->value() - delta.x());
					verticalScrollBar()->setValue(
						verticalScrollBar()->value() - delta.y());
					p_event->accept();
					return;
				}
				QGraphicsView::mouseMoveEvent(p_event);
			}

			void mouseReleaseEvent(QMouseEvent* p_event) override
			{
				if (p_event->button() == Qt::MiddleButton && m_panning) {
					m_panning = false;
					unsetCursor();
					p_event->accept();
					return;
				}
				QGraphicsView::mouseReleaseEvent(p_event);
			}

			void drawBackground(QPainter* p_painter, const QRectF& p_rect) override
			{
				const ThemeTokens& tokens = Theme::Tokens();
				p_painter->save();
				p_painter->fillRect(p_rect, tokens.window);
				constexpr qreal kGrid = 24.0;
				QColor minor = tokens.text;
				minor.setAlpha(18);
				QColor major = tokens.text;
				major.setAlpha(42);
				const qreal firstX = std::floor(p_rect.left() / kGrid) * kGrid;
				const qreal firstY = std::floor(p_rect.top() / kGrid) * kGrid;
				for (qreal x = firstX; x <= p_rect.right(); x += kGrid) {
					const bool isMajor = (static_cast<int>(std::llround(x / kGrid)) % 5) == 0;
					p_painter->setPen(QPen(isMajor ? major : minor, 0.0));
					p_painter->drawLine(QPointF(x, p_rect.top()), QPointF(x, p_rect.bottom()));
				}
				for (qreal y = firstY; y <= p_rect.bottom(); y += kGrid) {
					const bool isMajor = (static_cast<int>(std::llround(y / kGrid)) % 5) == 0;
					p_painter->setPen(QPen(isMajor ? major : minor, 0.0));
					p_painter->drawLine(QPointF(p_rect.left(), y), QPointF(p_rect.right(), y));
				}
				p_painter->restore();
			}

			void wheelEvent(QWheelEvent* p_event) override
			{
				const int delta = p_event->angleDelta().y();
				if (delta == 0) {
					QGraphicsView::wheelEvent(p_event);
					return;
				}
				const qreal current = transform().m11();
				const qreal factor = delta > 0 ? 1.15 : 1.0 / 1.15;
				if ((factor > 1.0 && current < 6.0) || (factor < 1.0 && current > 0.02)) {
					scale(factor, factor);
				}
				p_event->accept();
			}

			void mouseDoubleClickEvent(QMouseEvent* p_event) override
			{
				if (itemAt(p_event->pos()) == nullptr && scene() != nullptr) {
					resetTransform();
					fitInView(scene()->sceneRect(), Qt::KeepAspectRatio);
					p_event->accept();
					return;
				}
				QGraphicsView::mouseDoubleClickEvent(p_event);
			}

		private:
			bool m_panning = false;
			QPoint m_lastPanPos;
		};

		QLabel* MakePropertyKey(const QString& p_text, QWidget* p_parent)
		{
			auto* label = new QLabel(p_text, p_parent);
			label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
			label->setStyleSheet(QStringLiteral("color: %1;")
				.arg(Theme::Tokens().textDim.name(QColor::HexRgb)));
			return label;
		}

		QLabel* MakePropertyValue(QWidget* p_parent)
		{
			auto* label = new QLabel(QStringLiteral("—"), p_parent);
			label->setWordWrap(true);
			label->setTextInteractionFlags(Qt::TextSelectableByMouse);
			label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
			label->setStyleSheet(QStringLiteral("color: %1;")
				.arg(Theme::Tokens().text.name(QColor::HexRgb)));
			return label;
		}
	}

	TopologyStructureDialog::TopologyStructureDialog(
		QString p_objectName,
		Part::TopoShape p_shape,
		QWidget* p_parent)
		: QDialog(p_parent)
		, m_objectName(std::move(p_objectName))
		, m_shape(std::move(p_shape))
		, m_structure(Part::BuildShapeStructure(m_shape))
	{
		setWindowTitle(
			Language::Pick(QStringLiteral("拓扑结构 - "), QStringLiteral("Topology Structure - "))
			+ m_objectName);
		resize(1400, 820);
		setMinimumSize(820, 520);

		const ThemeTokens& tokens = Theme::Tokens();
		auto* rootLayout = new QVBoxLayout(this);
		rootLayout->setContentsMargins(0, 0, 0, 0);
		rootLayout->setSpacing(0);
		auto* splitter = new QSplitter(Qt::Horizontal, this);
		splitter->setHandleWidth(1);
		rootLayout->addWidget(splitter);

		auto* left = new QWidget(splitter);
		auto* leftLayout = new QVBoxLayout(left);
		leftLayout->setContentsMargins(0, 0, 0, 0);
		leftLayout->setSpacing(0);
		m_summary = new QLabel(left);
		m_summary->setWordWrap(true);
		m_summary->setTextInteractionFlags(Qt::TextSelectableByMouse);
		m_summary->setStyleSheet(QStringLiteral(
			"background-color: %1; color: %2; padding: 10px 14px;")
			.arg(tokens.window.name(QColor::HexRgb), tokens.text.name(QColor::HexRgb)));
		leftLayout->addWidget(m_summary);

		m_scene = new QGraphicsScene(this);
		m_view = new TopologyStructureView(m_scene, left);
		leftLayout->addWidget(m_view, 1);

		auto* panel = new QFrame(splitter);
		panel->setObjectName(QStringLiteral("topologyProperties"));
		panel->setMinimumWidth(280);
		panel->setMaximumWidth(400);
		panel->setStyleSheet(QStringLiteral(
			"QFrame#topologyProperties { background-color: %1; border-left: 1px solid %2; }")
			.arg(tokens.window.name(QColor::HexRgb), tokens.border.name(QColor::HexRgb)));
		auto* panelLayout = new QVBoxLayout(panel);
		panelLayout->setContentsMargins(18, 16, 18, 16);
		panelLayout->setSpacing(10);

		auto* heading = new QLabel(Language::Pick(
			QStringLiteral("属性"), QStringLiteral("Properties")), panel);
		QFont headingFont = heading->font();
		headingFont.setPointSizeF(12.0);
		headingFont.setBold(true);
		heading->setFont(headingFont);
		heading->setStyleSheet(QStringLiteral("color: %1;")
			.arg(tokens.text.name(QColor::HexRgb)));
		panelLayout->addWidget(heading);
		auto* separator = new QFrame(panel);
		separator->setFrameShape(QFrame::HLine);
		separator->setStyleSheet(QStringLiteral("color: %1;")
			.arg(tokens.border.name(QColor::HexRgb)));
		panelLayout->addWidget(separator);

		auto* form = new QFormLayout();
		form->setContentsMargins(0, 0, 0, 0);
		form->setHorizontalSpacing(12);
		form->setVerticalSpacing(9);
		form->setLabelAlignment(Qt::AlignLeft | Qt::AlignTop);
		form->setFormAlignment(Qt::AlignLeft | Qt::AlignTop);
		const auto addRow = [&](const QString& p_label, QLabel*& p_value) {
			p_value = MakePropertyValue(panel);
			form->addRow(MakePropertyKey(p_label, panel), p_value);
		};
		addRow(Language::Pick(QStringLiteral("类型"), QStringLiteral("Type")), m_propType);
		addRow(Language::Pick(QStringLiteral("朝向"), QStringLiteral("Orientation")), m_propOrientation);
		addRow(Language::Pick(QStringLiteral("闭合"), QStringLiteral("Closed")), m_propClosed);
		addRow(Language::Pick(QStringLiteral("退化"), QStringLiteral("Degenerated")), m_propDegenerated);
		addRow(Language::Pick(QStringLiteral("同范围"), QStringLiteral("SameRange")), m_propSameRange);
		addRow(Language::Pick(QStringLiteral("同参数"), QStringLiteral("SameParameter")), m_propSameParameter);
		addRow(Language::Pick(QStringLiteral("唯一索引（1-based）"),
			QStringLiteral("Unique index (1-based)")), m_propIndex);
		addRow(Language::Pick(QStringLiteral("树节点序号"), QStringLiteral("Tree node")), m_propOccurrence);
		addRow(Language::Pick(QStringLiteral("父节点"), QStringLiteral("Parent")), m_propParent);
		addRow(Language::Pick(QStringLiteral("子节点数"), QStringLiteral("Child count")), m_propChildCount);
		addRow(Language::Pick(QStringLiteral("子节点"), QStringLiteral("Children")), m_propChildren);
		panelLayout->addLayout(form);

		m_propertyHint = new QLabel(panel);
		m_propertyHint->setWordWrap(true);
		m_propertyHint->setStyleSheet(QStringLiteral("color: %1;")
			.arg(tokens.textDim.name(QColor::HexRgb)));
		panelLayout->addWidget(m_propertyHint);
		panelLayout->addStretch();

		splitter->addWidget(left);
		splitter->addWidget(panel);
		splitter->setStretchFactor(0, 1);
		splitter->setStretchFactor(1, 0);
		splitter->setSizes({ 1030, 300 });

		if (!m_structure.isNull) {
			QString summary = Language::Pick(QStringLiteral("对象："), QStringLiteral("Object: "))
				+ m_objectName + QStringLiteral("    |    ")
				+ Language::Pick(QStringLiteral("根类型："), QStringLiteral("Root type: "))
				+ TypeName(m_structure.rootType) + QStringLiteral("    |    ")
				+ Language::Pick(QStringLiteral("唯一子形状数量："),
					QStringLiteral("Unique sub-shape counts: "))
				+ QStringLiteral("Solid %1 · Shell %2 · Face %3 · Wire %4 · Edge %5 · Vertex %6")
					.arg(m_structure.solidCount).arg(m_structure.shellCount)
					.arg(m_structure.faceCount).arg(m_structure.wireCount)
					.arg(m_structure.edgeCount).arg(m_structure.vertexCount)
				+ QStringLiteral("    |    ")
				+ Language::Pick(
					QStringLiteral("索引按各类型 TopExp::MapShapes 的 1-based 顺序"),
					QStringLiteral("Indices are 1-based per-type TopExp::MapShapes order"));
			m_summary->setText(summary);
		}
		else {
			m_summary->setText(Language::Pick(
				QStringLiteral("该形状为空。"), QStringLiteral("The shape is empty.")));
		}

		BuildScene();
		connect(m_scene, &QGraphicsScene::selectionChanged, this, [this]() { UpdateDetail(); });
		UpdateDetail();
	}

	TopologyStructureDialog::~TopologyStructureDialog()
	{
		// QGraphicsScene emits selectionChanged when its items are cleared during child
		// destruction. The property labels may already be gone at that point, so stop the
		// connection before QObject destroys the dialog's children.
		if (m_scene != nullptr) {
			QObject::disconnect(m_scene, nullptr, this, nullptr);
		}
	}

	void TopologyStructureDialog::showEvent(QShowEvent* p_event)
	{
		QDialog::showEvent(p_event);
		if (!m_didInitialFit) {
			m_didInitialFit = true;
			QTimer::singleShot(0, this, [this]() { FitAll(); });
		}
	}

	void TopologyStructureDialog::BuildScene()
	{
		if (m_structure.isNull || m_structure.rootNode < 0 || m_structure.nodes.empty()) {
			return;
		}
		const int nodeCount = static_cast<int>(m_structure.nodes.size());
		std::vector<NodeVisual> visuals(static_cast<std::size_t>(nodeCount));
		for (int id = 0; id < nodeCount; ++id) {
			visuals[static_cast<std::size_t>(id)]
				= MakeNodeVisual(m_structure.nodes[static_cast<std::size_t>(id)]);
		}
		std::vector<int> depths(static_cast<std::size_t>(nodeCount), 0);
		std::vector<qreal> maxWidthByDepth;
		std::vector<bool> hasParent(static_cast<std::size_t>(nodeCount), false);
		std::function<void(int, int)> measure = [&](int p_node, int p_depth)
		{
			if (p_node < 0 || p_node >= nodeCount) {
				return;
			}
			depths[static_cast<std::size_t>(p_node)] = p_depth;
			if (maxWidthByDepth.size() <= static_cast<std::size_t>(p_depth)) {
				maxWidthByDepth.resize(static_cast<std::size_t>(p_depth) + 1, kNodeWidth);
			}
			maxWidthByDepth[static_cast<std::size_t>(p_depth)] = std::max(
				maxWidthByDepth[static_cast<std::size_t>(p_depth)],
				visuals[static_cast<std::size_t>(p_node)].width);
			for (const int child : m_structure.nodes[static_cast<std::size_t>(p_node)].children) {
				if (child < 0 || child >= nodeCount) {
					continue;
				}
				hasParent[static_cast<std::size_t>(child)] = true;
				measure(child, p_depth + 1);
			}
		};
		measure(m_structure.rootNode, 0);
		std::vector<qreal> columnX(maxWidthByDepth.size(), kLeft);
		qreal columnLeft = kLeft;
		for (std::size_t depth = 0; depth < maxWidthByDepth.size(); ++depth) {
			columnX[depth] = columnLeft;
			columnLeft += maxWidthByDepth[depth] + kColumnGap;
		}

		std::vector<QPointF> positions(static_cast<std::size_t>(nodeCount));
		qreal nextY = kTop;
		std::function<qreal(int)> layout = [&](int p_node) -> qreal
		{
			const Part::ShapeStructureNode& current
				= m_structure.nodes[static_cast<std::size_t>(p_node)];
			qreal centerY = 0.0;
			if (current.children.empty()) {
				centerY = nextY + kNodeHeight / 2.0;
				nextY += kNodeHeight + kRowGap;
			}
			else {
				qreal firstChildY = 0.0;
				qreal lastChildY = 0.0;
				bool first = true;
				for (const int child : current.children) {
					const qreal childY = layout(child);
					if (first) {
						firstChildY = childY;
						lastChildY = childY;
						first = false;
					}
					else {
						lastChildY = childY;
					}
				}
				centerY = (firstChildY + lastChildY) / 2.0;
			}
			positions[static_cast<std::size_t>(p_node)] = QPointF(
				columnX[static_cast<std::size_t>(depths[static_cast<std::size_t>(p_node)])],
				centerY - kNodeHeight / 2.0);
			return centerY;
		};
		layout(m_structure.rootNode);

		for (int id = 0; id < nodeCount; ++id) {
			const Part::ShapeStructureNode& shapeNode
				= m_structure.nodes[static_cast<std::size_t>(id)];
			const bool hasChildren = !shapeNode.children.empty();
			auto* item = new TopologyNodeItem(
				id, shapeNode.type, shapeNode.index,
				visuals[static_cast<std::size_t>(id)],
				hasParent[static_cast<std::size_t>(id)], hasChildren);
			item->setPos(positions[static_cast<std::size_t>(id)]);
			item->setZValue(1.0);
			m_scene->addItem(item);
		}

		for (int parentId = 0; parentId < nodeCount; ++parentId) {
			const auto& children
				= m_structure.nodes[static_cast<std::size_t>(parentId)].children;
			for (const int childId : children) {
				if (childId < 0 || childId >= nodeCount) {
					continue;
				}
				const QPointF start = positions[static_cast<std::size_t>(parentId)]
					+ QPointF(visuals[static_cast<std::size_t>(parentId)].width - 4.0,
						kNodeHeight / 2.0);
				const QPointF end = positions[static_cast<std::size_t>(childId)]
					+ QPointF(4.0, kNodeHeight / 2.0);
				const qreal bend = std::max(28.0, (end.x() - start.x()) * 0.5);
				QPainterPath path(start);
				path.cubicTo(
					QPointF(start.x() + bend, start.y()),
					QPointF(end.x() - bend, end.y()), end);
				auto* edge = new QGraphicsPathItem(path);
				QColor edgeColor = visuals[static_cast<std::size_t>(childId)].color;
				edgeColor.setAlpha(205);
				QPen pen(edgeColor, 1.8);
				pen.setCapStyle(Qt::RoundCap);
				edge->setPen(pen);
				edge->setBrush(Qt::NoBrush);
				edge->setZValue(0.0);
				m_scene->addItem(edge);
			}
		}

		m_scene->setSceneRect(
			m_scene->itemsBoundingRect().adjusted(-kLeft, -24.0, kLeft, kBottom));
	}

	void TopologyStructureDialog::FitAll()
	{
		if (m_view == nullptr || m_scene == nullptr) {
			return;
		}
		m_view->resetTransform();
		m_view->fitInView(m_scene->sceneRect(), Qt::KeepAspectRatio);
	}

	void TopologyStructureDialog::UpdateDetail()
	{
		if (m_propType == nullptr || m_propertyHint == nullptr) {
			return;
		}
		QLabel* const values[] = {
			m_propType, m_propOrientation, m_propClosed, m_propDegenerated, m_propSameRange,
			m_propSameParameter,
			m_propIndex, m_propOccurrence, m_propParent,
			m_propChildCount, m_propChildren
		};
		const auto clearValues = [&values]() {
			for (QLabel* value : values) {
				value->setText(QStringLiteral("—"));
			}
		};
		if (m_structure.isNull) {
			clearValues();
			m_propertyHint->setText(QStringLiteral("—"));
			m_propertyHint->setVisible(true);
			return;
		}
		const QList<QGraphicsItem*> selected = m_scene->selectedItems();
		TopologyNodeItem* node = nullptr;
		for (QGraphicsItem* item : selected) {
			node = dynamic_cast<TopologyNodeItem*>(item);
			if (node != nullptr) {
				break;
			}
		}
		if (node == nullptr) {
			clearValues();
			m_propertyHint->setText(Language::Pick(
				QStringLiteral("在左侧点击一个节点查看它的属性。"),
				QStringLiteral("Select a node on the left to inspect its properties.")));
			m_propertyHint->setVisible(true);
			return;
		}

		const int treeNodeId = node->treeNodeId();
		if (treeNodeId < 0 || treeNodeId >= static_cast<int>(m_structure.nodes.size())) {
			clearValues();
			return;
		}
		const Part::ShapeStructureNode& treeNode
			= m_structure.nodes[static_cast<std::size_t>(treeNodeId)];
		QString parent = QStringLiteral("—");
		for (int i = 0; i < static_cast<int>(m_structure.nodes.size()); ++i) {
			const auto& children = m_structure.nodes[static_cast<std::size_t>(i)].children;
			if (std::find(children.begin(), children.end(), treeNodeId) != children.end()) {
				parent = NodeDisplayName(m_structure.nodes[static_cast<std::size_t>(i)]);
				break;
			}
		}
		QStringList children;
		for (const int childId : treeNode.children) {
			if (childId >= 0 && childId < static_cast<int>(m_structure.nodes.size())) {
				const auto& child = m_structure.nodes[static_cast<std::size_t>(childId)];
				children.push_back(NodeDisplayName(child));
			}
		}
		m_propType->setText(NodeTypeText(treeNode));
		m_propOrientation->setText(
			treeNode.kind == Part::ShapeStructureNodeKind::TopoDS
				? OrientationText(treeNode.orientation)
				: QStringLiteral("—"));
		const bool isTopoDS = treeNode.kind == Part::ShapeStructureNodeKind::TopoDS;
		const bool isEdge = isTopoDS && treeNode.type == TopAbs_EDGE;
		m_propClosed->setText(isTopoDS
			? (treeNode.closed ? QStringLiteral("true") : QStringLiteral("false"))
			: QStringLiteral("—"));
		m_propDegenerated->setText(isEdge
			? (treeNode.degenerated ? QStringLiteral("true") : QStringLiteral("false"))
			: QStringLiteral("—"));
		m_propSameRange->setText(isEdge
			? (treeNode.sameRange ? QStringLiteral("true") : QStringLiteral("false"))
			: QStringLiteral("—"));
		m_propSameParameter->setText(isEdge
			? (treeNode.sameParameter ? QStringLiteral("true") : QStringLiteral("false"))
			: QStringLiteral("—"));
		m_propIndex->setText(treeNode.index > 0
			? QStringLiteral("#%1").arg(treeNode.index)
			: QStringLiteral("—"));
		m_propOccurrence->setText(QStringLiteral("%1 / %2")
			.arg(treeNodeId + 1).arg(m_structure.nodes.size()));
		m_propParent->setText(parent);
		m_propChildCount->setText(QString::number(treeNode.children.size()));
		m_propChildren->setText(FormatNeighbours(children));
		m_propertyHint->setVisible(false);
	}
}
