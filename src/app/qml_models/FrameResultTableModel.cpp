#include "FrameResultTableModel.h"

FrameResultTableModel::FrameResultTableModel ( QObject* parent ) : QAbstractTableModel ( parent ) {
}

FrameResultTableModel::~FrameResultTableModel () = default;

int FrameResultTableModel::rowCount ( const QModelIndex& parent ) const {
	return parent.isValid () ? 0 : static_cast<int>(m_boxes.size ());
}

int FrameResultTableModel::columnCount ( const QModelIndex& parent ) const {
	return parent.isValid () ? 0 : static_cast<int>(ColumnCount);
}

QString FrameResultTableModel::classNameOf ( int cls ) const {
	if (cls >= 0 && cls < m_classNames.size ())
		return m_classNames[cls];
	return QStringLiteral ( "未知类别（%1）" ).arg ( cls );
}

QString FrameResultTableModel::centerText ( const Box& box ) {
	return QStringLiteral ( "(%1, %2)" )
		.arg ( QString::number ( box.x, 'f', 1 ) )
		.arg ( QString::number ( box.y, 'f', 1 ) );
}

QVariant FrameResultTableModel::data ( const QModelIndex& index, int role ) const {
	if (!index.isValid () || index.row () < 0 || index.row () >= m_boxes.size ())
		return {};

	const Box& box = m_boxes[index.row ()];

	if (role == Qt::DisplayRole) {
		switch (index.column ()) {
		case ClassName:  return classNameOf ( box.cls );
		case Confidence: return QString::number ( box.conf, 'f', 3 );
		case Center:     return centerText ( box );
		case Width:      return QString::number ( box.w, 'f', 1 );
		case Height:     return QString::number ( box.h, 'f', 1 );
		default:         return {};
		}
	}

	switch (role) {
	case ClassNameRole:  return classNameOf ( box.cls );
	case ConfidenceRole: return box.conf;
	case CenterRole:     return centerText ( box );
	case WidthRole:      return box.w;
	case HeightRole:     return box.h;
	default:             return {};
	}
}

QVariant FrameResultTableModel::headerData ( int section, Qt::Orientation orientation, int role ) const {
	if (orientation == Qt::Vertical)
		return (role == Qt::DisplayRole) ? QVariant ( section + 1 ) : QVariant ();

	if (role == Qt::TextAlignmentRole)
		return static_cast<int>(Qt::AlignLeft | Qt::AlignVCenter);
	if (role != Qt::DisplayRole)
		return {};

	switch (section) {
	case ClassName:  return QStringLiteral ( "类别名" );
	case Confidence: return QStringLiteral ( "置信度" );
	case Center:     return QStringLiteral ( "中心点" );
	case Width:      return QStringLiteral ( "宽度" );
	case Height:     return QStringLiteral ( "高度" );
	default:         return {};
	}
}

QHash<int, QByteArray> FrameResultTableModel::roleNames () const {
	return {
		{ Qt::DisplayRole, "display" },
		{ ClassNameRole,  "className" },
		{ ConfidenceRole, "confidence" },
		{ CenterRole,     "center" },
		{ WidthRole,      "boxWidth" },
		{ HeightRole,     "boxHeight" },
	};
}

void FrameResultTableModel::setClassNames ( const QStringList& classNames ) {
	if (m_classNames == classNames)
		return;
	m_classNames = classNames;
	if (!m_boxes.isEmpty ())
		emit dataChanged ( index ( 0, ClassName ),
						   index ( static_cast<int>(m_boxes.size ()) - 1, static_cast<int>(ColumnCount) - 1 ),
						   { Qt::DisplayRole, ClassNameRole } );
}

void FrameResultTableModel::appendResult ( const QVector<Box>& result ) {
	++m_currentFrameSeq;
	// 复用表格数据：
	if (result.size () != m_boxes.size ()) {
		// 表格行数变了，重置model
		beginResetModel ();
		m_boxes = result;
		endResetModel ();
	} else {
		//表格行数没变就覆盖数据不重建
		m_boxes = result;
		if (!m_boxes.isEmpty ())
			emit dataChanged ( index ( 0, 0 ),
							   index ( static_cast<int>(m_boxes.size ()) - 1, static_cast<int>(ColumnCount) - 1 ) );
	}
	emit currentFrameSeqChanged ();
	emit objectCountChanged ();
}

void FrameResultTableModel::reset () {
	beginResetModel ();
	m_boxes.clear ();
	m_currentFrameSeq = 0;
	endResetModel ();
	emit currentFrameSeqChanged ();
	emit objectCountChanged ();
}
