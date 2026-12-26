-- Run in batch mode from the repository root. Never save the source documents.
local assets = app.fs.joinPath(app.fs.currentPath, "assets")
local output = app.params["output_dir"] or assets

local function includeEmitterTrim(sprite)
  -- The hidden trim layer also contains a copy on the first healing frame.
  -- Reveal only the emitter tag, leaving all other hidden artwork out.
  for _, tag in ipairs(sprite.tags) do
    if tag.name == "earth_emitter" then
      for _, layer in ipairs(sprite.layers) do
        if layer.name == "Layer 2" and not layer.isVisible and layer:cel(tag.fromFrame) then
          for _, cel in ipairs(layer.cels) do
            if cel.frameNumber < tag.fromFrame.frameNumber or cel.frameNumber > tag.toFrame.frameNumber then
              cel.opacity = 0
            end
          end
          layer.isVisible = true
        end
      end
    end
  end
end

local function exportSheet(name, columns)
  local sprite = assert(app.open(app.fs.joinPath(assets, name .. ".aseprite")))
  if name == "sprite_sheet" then includeEmitterTrim(sprite) end
  app.command.ExportSpriteSheet {
    ui = false, askOverwrite = false, openGenerated = false,
    type = SpriteSheetType.ROWS, columns = columns or #sprite.frames,
    textureFilename = app.fs.joinPath(output, name .. ".png"),
    dataFilename = app.fs.joinPath(output, name .. "_aseprite.json"),
    dataFormat = SpriteSheetDataFormat.JSON_HASH, filenameFormat = "{title} {frame}.{extension}",
    borderPadding = 0, shapePadding = 0, innerPadding = 0, extrude = false,
    trimSprite = false, trim = false, trimByGrid = false, ignoreEmpty = false, mergeDuplicates = false,
    listLayers = true, listTags = true, listSlices = name == "sprite_sheet",
  }
  sprite:close()
end

exportSheet("sprite_sheet", 4)
exportSheet("sprite_sheet_128x128")
