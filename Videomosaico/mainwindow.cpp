#include "mainwindow.h"
#include "ui_mainwindow.h"

#include <opencv2/core.hpp>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
{
    ui->setupUi(this);
    ui->statusbar->showMessage(tr("OpenCV %1").arg(QString::fromStdString(cv::getVersionString())));
}

MainWindow::~MainWindow()
{
    delete ui;
}
