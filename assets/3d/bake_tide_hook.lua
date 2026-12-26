-- Run from the repository root after rendering tide_hook.blend (see README).
-- Stage two full Aseprite documents. Never overwrite the artist's originals.
local join = app.fs.joinPath
local assets = join(app.fs.currentPath, "assets")
local out = join(app.fs.currentPath, "build", "tide_hook")
local pc = app.pixelColor
local ink = pc.rgba(49, 49, 49, 255)
local skin = pc.rgba(200, 172, 132, 255)
local shadow = pc.rgba(135, 100, 100, 255)
local brass = pc.rgba(154, 112, 24, 255)
local directions = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}}

-- Keep one palette entry per pixel. Weight white glints slightly higher
-- than the adjacent silver so thin specular details survive downsampling.
local function sample(image, x, y, block)
  local votes, opaque, best, chosen = {}, 0, 0, 0
  for v = y * block, (y + 1) * block - 1 do
    for u = x * block, (x + 1) * block - 1 do
      local color = image:getPixel(u, v)
      if pc.rgbaA(color) > 128 then
        local weight = pc.rgbaR(color) > 237 and 1.22 or 1
        votes[color] = (votes[color] or 0) + weight
        if votes[color] > best then best, chosen = votes[color], color end
        opaque = opaque + 1
      end
    end
  end
  if opaque < block * block * .36 then return 0 end
  if chosen == pc.rgba(228, 228, 228, 255) then return pc.rgba(199, 199, 199, 255) end
  if chosen == pc.rgba(201, 199, 199, 255) then return pc.rgba(188, 186, 187, 255) end
  return chosen
end

-- Remove isolated bumps on otherwise flat bevels without shortening the barb.
local function bump(image, x, y, dx, dy)
  if image:getPixel(x+dx, y+dy) ~= 0 or image:getPixel(x-dy, y+dx) ~= 0
      or image:getPixel(x+dy, y-dx) ~= 0 then return false end
  for i = -2, 2 do
    if image:getPixel(x-dx+i*dy, y-dy-i*dx) == 0 then return false end
  end
  return true
end

local function bake(number, block)
  block = block or 4
  local render = Image{fromFile=join(out, string.format("%03d.png", number))}
  assert(render.width == 512 and render.height == 512, "Expected 512px Blender frames")
  local b = render:shrinkBounds()
  assert(b.width > 0 and b.height > 0, "Empty Blender frame " .. number)
  local art = Image(128, 128)
  local offset = 64 - 256 // block
  for y = b.y // block, (b.y + b.height - 1) // block do
    for x = b.x // block, (b.x + b.width - 1) // block do
      art:drawPixel(x + offset, y + offset, sample(render, x, y, block))
    end
  end

  local raw = art:clone()
  local bounds = art:shrinkBounds()
  for y = bounds.y, bounds.y + bounds.height - 1 do
    for x = bounds.x, bounds.x + bounds.width - 1 do
      if raw:getPixel(x, y) ~= 0 then
        for _, d in ipairs(directions) do
          if bump(raw, x, y, d[1], d[2]) then art:drawPixel(x, y, 0) end
        end
      end
    end
  end
  local outlined = art:clone()
  for y = bounds.y - 1, bounds.y + bounds.height do
    for x = bounds.x - 1, bounds.x + bounds.width do
      if art:getPixel(x, y) == 0 then
        for _, d in ipairs(directions) do
          if art:getPixel(x + d[1], y + d[2]) ~= 0 then outlined:drawPixel(x, y, ink) end
        end
      end
    end
  end
  return outlined
end

local function find(items, name)
  for _, item in ipairs(items) do if item.name == name then return item end end
  error("Missing " .. name)
end

local function replace(layer, frame, image)
  local cel = assert(layer:cel(frame), "Missing hook cel " .. frame)
  local b = image:shrinkBounds()
  cel.image = Image(image, b)
  cel.position = Point(b.x, b.y)
end

local wizard = assert(app.open(join(assets, "128x128_modular", "wizzard_128x128.aseprite")))
local hook = find(wizard.layers, "tide_hook")
local staff = find(wizard.layers, "staff")
local body = find(wizard.layers, "main")
-- The sword is in the wizard's anatomical right hand. Looking west the
-- visible cuff is the empty left hand. Keep the grip behind the cloak
-- until the right wrist actually emerges on the follow-through.
local function farArm(direction, step)
  if direction == "n" then return true end
  if direction == "nw" or direction == "w" or direction == "sw" then
    return step < 3 or step > 6
  end
  return direction == "ne" and step >= 3 and step <= 6
end
local function poses(tagName, first, count)
  local tag = find(wizard.tags, tagName)
  assert(tag.toFrame.frameNumber - tag.fromFrame.frameNumber + 1 == count, "Changed pose count in " .. tagName)
  for i = 0, count - 1 do
    local frame = tag.fromFrame.frameNumber + i
    local art = bake(first + i)
    if farArm(tagName:match("([^_]+)$"), i) then
      local robe = assert(body:cel(frame))
      for pixel in robe.image:pixels() do
        if pc.rgbaA(pixel()) > 0 then
          art:drawPixel(robe.position.x + pixel.x, robe.position.y + pixel.y, 0)
        end
      end
    else
      -- Bring the fingers in front of the metal using the existing hand cels.
      local hand = assert(staff:cel(frame))
      for pixel in hand.image:pixels() do
        local color = pixel()
        if color == skin or color == shadow then
          art:drawPixel(hand.position.x + pixel.x, hand.position.y + pixel.y, color)
        end
      end
    end
    if tagName == "wiz_walk_se" or tagName == "wiz_idle_se" or
        (tagName == "wiz_sword_attack_se" and (i == 0 or i == count - 1)) then
      local y = tagName == "wiz_walk_se" and i == 1 and 75 or 73
      local x = y == 75 and 56 or 57
      art:drawPixel(x, y + 1, skin)
      art:drawPixel(x + 1, y, skin)
      art:drawPixel(x + 1, y + 1, skin)
      art:drawPixel(x + 1, y + 2, brass)
      art:drawPixel(x + 2, y + 1, brass)
    end
    replace(hook, frame, art)
  end
end
local walk = 1
for i, dir in ipairs({"nw", "n", "ne", "e", "se", "s", "sw", "w"}) do
  local count = (dir == "n" or dir == "s") and 3 or 2
  poses("wiz_walk_" .. dir, walk, count)
  poses("wiz_idle_" .. dir, 19 + i, 1)
  walk = walk + count
end
local starts = {29, 50, 60, 70, 80, 90, 100, 111}
for i, dir in ipairs({"e", "ne", "n", "nw", "w", "sw", "s", "se"}) do
  poses("wiz_sword_attack_" .. dir, starts[i], 9)
end
wizard:saveAs(join(out, "wizzard_128x128.aseprite"))
wizard:close()

local sheet = assert(app.open(join(assets, "sprite_sheet.aseprite")))
local items = find(sheet.layers, "Tide Hook")
local roll = find(sheet.tags, "tide_hook_flight")
assert(roll.toFrame.frameNumber - roll.fromFrame.frameNumber + 1 == 24)
for i = 0, 23 do
  replace(items, roll.fromFrame.frameNumber + i, Image(bake(120 + i), Rectangle(48, 48, 32, 32)))
end
for tag, block in pairs({tide_hook_item=3, tide_hook_item_drop=4}) do
  local art = bake(144, block)
  local b = art:shrinkBounds()
  assert(b.width <= 32 and b.height <= 32)
  local icon = Image(32, 32)
  icon:drawImage(art, Point((32 - b.width) // 2 - b.x, (32 - b.height) // 2 - b.y))
  replace(items, find(sheet.tags, tag).fromFrame.frameNumber, icon)
end
sheet:saveAs(join(out, "sprite_sheet.aseprite"))
sheet:close()
print("Tide Hook staged in " .. out)
