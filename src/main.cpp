// SPDX-License-Identifier: GPL-2.0-or-later
#include "crteffect.h"

namespace KWin
{

KWIN_EFFECT_FACTORY_SUPPORTED(CrtEffect, "metadata.json", return CrtEffect::supported();)

} // namespace KWin

#include "main.moc"
