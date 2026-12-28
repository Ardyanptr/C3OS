local key = "Ready"
local saved = ""

function onStart()
    saved = prism.load()
    prism.log("Probe started")
end

function onInput(button)
    key = button
    prism.log(button)
    if button == "OK" then
        saved = "Saved"
        prism.save(saved)
    end
end

function onDraw()
    prism.display.text(3, 10, "PRISM / ADMIN PROBE")
    prism.display.text(3, 24, "Heap " .. tostring(prism.heap()))
    prism.display.text(3, 37, "Input " .. key)
    prism.display.text(3, 50, "Volume " .. saved)
    prism.display.text(3, 62, "OK Save   ACTION Back")
end

function onStop()
    prism.log("Probe stopped")
end
