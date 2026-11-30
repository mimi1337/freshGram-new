// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "rpl/producer.h"
#include "ui/text/text_entity.h"

class QImage;

namespace Core {
class ScreenshotProtection;
} // namespace Core

namespace AyuFeatures::StreamerMode {

void init(Core::ScreenshotProtection &protection, rpl::lifetime &lifetime);

[[nodiscard]] bool spoilersActive();
void refresh();
[[nodiscard]] rpl::producer<bool> spoilersActiveValue();
[[nodiscard]] rpl::producer<TextWithEntities> spoilered(
	rpl::producer<TextWithEntities> text);
void spoilerImage(QImage &image);

} // namespace AyuFeatures::StreamerMode
