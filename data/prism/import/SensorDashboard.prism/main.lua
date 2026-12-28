local mm, hold = -1, false

function onTick()
    if not hold then mm = prism.distance() end
end

function onInput(key)
    if key == "OK" then hold = not hold end
end

function onDraw()
    prism.display.text(3, 10, "PRISM / VL53L0X")
    prism.display.text(3, 23, hold and "HOLD" or "LIVE")
    if mm >= 0 then
        prism.display.text(3, 38, "Distance   " .. mm .. " mm")
    else
        prism.display.text(3, 38, "No recent sample")
        prism.display.text(3, 49, "Check Pocket Detection")
    end
    prism.display.text(3, 62, "OK Hold   ACTION Back")
end
