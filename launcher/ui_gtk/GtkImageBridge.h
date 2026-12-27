// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QIcon>
#include <QImage>
#include <QPixmap>
#include <QString>
#include "ui_gtk/GtkCompat.h"

#include "minecraft/auth/MinecraftAccount.h"

namespace PrismGtk {

// Converts a QImage into a newly referenced GdkTexture* (caller must g_object_unref).
GdkTexture* textureFromQImage(const QImage& image);

// Converts a QIcon into a crisp rounded GdkTexture* at `size x size` pixels.
GdkTexture* textureFromQIcon(const QIcon& icon, int size, int cornerRadius = 0);

// Loads a Prism instance icon by key via APPLICATION->icons() with optional rounded corners.
GdkTexture* textureForInstanceIcon(const QString& iconKey, int size, int cornerRadius = 12);

// Loads an account's 2D Minecraft face (head + hat overlay) with nearest-neighbor scaling.
GdkTexture* textureForAccountFace(const MinecraftAccountPtr& account, int size);

// Software 3D z-buffered Minecraft character bust (head + hat + torso + jacket + arms)
// matching the bottom-left character avatar in the reference design.
GdkTexture* renderSkinBustTexture(const QByteArray& skinPng, bool slim, int size = 76);

// Renders a QR code from text using libqrencode into a GdkTexture*.
GdkTexture* renderQrCodeTexture(const QString& data, int size = 220);

}  // namespace PrismGtk
