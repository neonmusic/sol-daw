#pragma once

// I comandi del menu Modifica. Il piano roll e la vista tracce dicono quali possono fare adesso
// (gli altri restano grigi nel menu) e li eseguono sulle note o sul clip scelti.
enum class EditCommand { undo, redo, cut, copy, paste, duplicate, remove, selectAll, split, quantize };
