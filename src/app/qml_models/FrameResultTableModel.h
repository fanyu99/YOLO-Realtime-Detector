#pragma once
#include <QAbstractTableModel>
#include <QtQmlIntegration/QtQmlIntegration>
#include <QString>
#include <QStringList>
#include <QVector>
#include "Box.h"

// 每帧的TableModel显示
// View显示当前帧的检测结果
class FrameResultTableModel : public QAbstractTableModel {
	Q_OBJECT
	QML_ANONYMOUS
	Q_PROPERTY ( quint64 currentFrameSeq READ currentFrameSeq NOTIFY currentFrameSeqChanged )
	Q_PROPERTY ( int objectCount READ objectCount NOTIFY objectCountChanged )
public:
	enum Column {
		ClassName = 0,	// 类别名
		Confidence,		// 置信度
		Center,			// 检测框中心坐标
		Width,			// 检测框宽度
		Height,			// 检测框高度
		ColumnCount
	};
	Q_ENUM ( Column )

	enum Role {
		ClassNameRole = Qt::UserRole + 1,
		ConfidenceRole,
		CenterRole,
		WidthRole,
		HeightRole
	};
	Q_ENUM ( Role )

	explicit FrameResultTableModel ( QObject* parent = nullptr );
	~FrameResultTableModel () override;

	quint64 currentFrameSeq () const { return m_currentFrameSeq; }
	int objectCount () const { return static_cast<int>(m_boxes.size ()); }

	int rowCount ( const QModelIndex& parent = {} ) const override;
	int columnCount ( const QModelIndex& parent = {} ) const override;
	QVariant data ( const QModelIndex& index, int role ) const override;
	QVariant headerData ( int section, Qt::Orientation orientation, int role ) const override;
	QHash<int, QByteArray> roleNames () const override;

	// 类别名
	void setClassNames ( const QStringList& classNames );
	// 覆盖写当前帧的结果
	void appendResult ( const QVector<Box>& result );
	// 新作业/换帧源时清空
	void reset ();

signals:
	void currentFrameSeqChanged ();
	void objectCountChanged ();

private:
	QString classNameOf ( int cls ) const;
	// 中心点（1位小数）
	static QString centerText ( const Box& box );
	// 预创建行文本
	QStringList buildRowText ( const Box& box ) const;

	QVector<Box> m_boxes;				// 当前帧的检测框
	QVector<QStringList> m_rowTexts;	// 每行预格式化的显示文本
	QStringList m_classNames;			// 类别名，与 box.cls 下标对应
	quint64 m_currentFrameSeq{ 0 };
};
