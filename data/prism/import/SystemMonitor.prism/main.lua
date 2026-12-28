local heap, used, size, seconds = 0, 0, 0, 0

function onTick()
    heap = prism.heap()
    seconds = prism.uptime()
    if size == 0 or seconds % 5 == 0 then
        used, size = prism.disk()
    end
end

function onDraw()
    prism.display.text(3, 10, "PRISM / SYSTEM MONITOR")
    prism.display.text(3, 24, "Heap free   " .. heap // 1024 .. " KiB")
    prism.display.text(3, 35, "FS used     " .. used // 1024 .. " KiB")
    prism.display.text(3, 46, "FS total    " .. size // 1024 .. " KiB")
    prism.display.text(3, 60, "Uptime      " .. seconds .. " s")
end
