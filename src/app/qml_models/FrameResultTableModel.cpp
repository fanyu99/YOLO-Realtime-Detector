#include "FrameResultTableModel.h"
#include <algorithm>

namespace {
	// 比较两行是否完全相同，相同就没必要发更改信号给view刷新
	bool boxIsEqual ( const Box& a, const Box& b ) {
		return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h
			&& a.conf == b.conf && a.cls == b.cls;
	}
}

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

QStringList FrameResultTableModel::buildRowText ( const Box& box ) const {
	return {
		classNameOf ( box.cls ),
		QString::number ( box.conf, 'f', 3 ),
		centerText ( box ),
		QString::number ( box.w, 'f', 1 ),
		QString::number ( box.h, 'f', 1 ),
	};
}

QVariant FrameResultTableModel::data ( const QModelIndex& index, int role ) const {
	if (!index.isValid () || index.row () < 0 || index.row () >= m_boxes.size ())
		return {};

	const Box& box = m_boxes[index.row ()];

	if (role == Qt::DisplayRole) {
		const int column = index.column ();
		if (column >= 0 && column < ColumnCount)
			return m_rowTexts[index.row ()][column];
		return {};
	}

	switch (role) {
	case ClassNameRole:  return m_rowTexts[index.row ()][ClassName];
	case ConfidenceRole: return box.conf;
	case CenterRole:     return m_rowTexts[index.row ()][Center];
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
	for (int row = 0; row < m_boxes.size (); ++row)
		m_rowTexts[row][ClassName] = classNameOf ( m_boxes[row].cls );
	if (!m_boxes.isEmpty ())
		emit dataChanged ( index ( 0, ClassName ),
						   index ( static_cast<int>(m_boxes.size ()) - 1, ClassName ),
						   { Qt::DisplayRole, ClassNameRole } );
}

void FrameResultTableModel::appendResult ( const QVector<Box>& result ) {
	++m_currentFrameSeq;

	const int oldCount = static_cast<int>(m_boxes.size ());
	const int newCount = static_cast<int>(result.size ());

	if (newCount > oldCount) {		 // 新增行insertRows
		beginInsertRows ( QModelIndex (), oldCount, newCount - 1 );
		for (int i = oldCount; i < newCount; ++i) {
			m_boxes.append ( result[i] );
			m_rowTexts.append ( buildRowText ( result[i] ) );
		}
		endInsertRows ();
	} else if (newCount < oldCount) {	  // 删除行
		beginRemoveRows ( QModelIndex (), newCount, oldCount - 1 );
		m_boxes.resize ( newCount );
		m_rowTexts.resize ( newCount );
		endRemoveRows ();
	}

	// 行数一样，就进行更新
	// 只发不同的行变更信号进行view刷新
	const int common = std::min ( oldCount, newCount );
	for (int row = 0; row < common; ++row) {
		if (boxIsEqual ( m_boxes[row], result[row] ))
			continue;
		m_boxes[row] = result[row];
		m_rowTexts[row] = buildRowText ( result[row] );
		emit dataChanged ( index ( row, 0 ),
						   index ( row, static_cast<int>(ColumnCount) - 1 ) );
	}

	emit currentFrameSeqChanged ();
	emit objectCountChanged ();
}

void FrameResultTableModel::reset () {
	beginResetModel ();
	m_boxes.clear ();
	m_rowTexts.clear ();
	m_currentFrameSeq = 0;
	endResetModel ();
	emit currentFrameSeqChanged ();
	emit objectCountChanged ();
}
