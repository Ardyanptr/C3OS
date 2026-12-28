local value = 0

function onStart()
    local saved = prism.load()
    if saved ~= "" then value = saved + 0 end
    prism.log("Counter loaded")
end

function onInput(key)
    if key == "UP" then value = value + 1 end
    if key == "DOWN" then value = value - 1 end
    if key == "OK" then
        if prism.save(tostring(value)) then
            prism.log("Saved " .. value)
            prism.notify("Counter saved")
        end
    end
end

function onDraw()
    prism.display.text(3, 10, "PRISM / COUNTER")
    prism.display.text(3, 22, "-----------------------")
    prism.display.text(12, 36, "Value    " .. value)
    prism.display.text(3, 50, "UP +1    DOWN -1")
    prism.display.text(3, 62, "OK Save   ACTION Back")
end
