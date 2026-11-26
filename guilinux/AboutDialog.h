// AboutDialog.h
// Modal "About FView" dialog — Qt counterpart of guiwin32/dialogs/AboutDialog.rc.
// Shows the build stamp and the three file locations the app actually uses, so a
// support question about "which settings file?" is answerable from the running app.

#pragma once

class QWidget;

/// Show the modal About dialog. Nothing to return — it is informational.
void showAboutDialog(QWidget* parent);
