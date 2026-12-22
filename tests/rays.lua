-- Кадр 320x200. Карта, таблица камер, текстуры, освещение, небо и экран живут в RAM.
return function(assemble)
    return {assemble([[
        iconst zero 0
        iconst width 320
        iconst height 200
        iconst horizon 96
        iconst maximum 15
        dconst Dzero 0
        dconst Done 1
        dconst Dscale 65536
        dconst Dfocal 160
        dconst Dheight 120
        dconst Dx 3.375
        dconst Dy 8.52
        dconst Dlight 24
        dconst Dhalf 0.5
        dconst Dtex 64

    frame:
        muli t phase 12
        load32 u t 256
        load32 v t 260
        load32 shift t 264
        itod DforwardX u
        itod DforwardY v
        ddiv DforwardX DforwardX Dscale
        ddiv DforwardY DforwardY Dscale

        iconst at 0
        iconst row 0
    sky:
        iconst x 0
        shli base row 9
    skyPixel:
        add t x shift
        andi t t 511
        add t t base
        load8 texel t 32768
        store8 texel at 98304
        addi at at 1
        addi x x 1
        blt x width @skyPixel
        addi row row 1
        blt row horizon @sky

    floor:
        sub t row horizon
        itod Da t
        dadd Da Da Dhalf
        ddiv Ddist Dheight Da
        ddiv Da Dlight Ddist
        dtoi shade Da
        addi shade shade 2
        blt shade maximum @floorLight
        mov shade maximum
    floorLight:
        shli shade shade 8
        dadd Da DforwardX DforwardY
        dsub Db DforwardY DforwardX
        dmul Da Da Ddist
        dmul Db Db Ddist
        dadd Da Da Dx
        dadd Db Db Dy
        dmul Da Da Dscale
        dmul Db Db Dscale
        dtoi u Da
        dtoi v Db
        dmul Da Ddist Dscale
        ddiv Da Da Dfocal
        dmul Db Da DforwardY
        dmul Da Da DforwardX
        dsub Db Dzero Db
        dtoi du Db
        dtoi dv Da
        add stop at width
    floorPixel:
        shri a u 10
        andi a a 63
        shri b v 4
        andi b b 4032
        bor t a b
        load8 texel t 20480
        add texel texel shade
        load8 texel texel 24576
        store8 texel at 98304
        addi at at 1
        add u u du
        add v v dv
        blt at stop @floorPixel
        addi row row 1
        blt row height @floor

        iconst x 0
    column:
        itod Da x
        dadd Da Da Dhalf
        ddiv Da Da Dfocal
        dsub Da Da Done
        dmul Db DforwardY Da
        dsub Drx DforwardX Db
        dmul Db DforwardX Da
        dadd Dry DforwardY Db
        dtoi a Dx
        dtoi b Dy
        shli t b 4
        add cell t a
        itod Da a
        itod Db b
        dsub Da Dx Da
        dsub Db Dy Db
        ddiv Ddx Done Drx
        ddiv Ddy Done Dry
        blt Drx Dzero @negX
        iconst sx 1
        dsub Da Done Da
        jmp @testY
    negX:
        iconst sx -1
        dsub Ddx Dzero Ddx
    testY:
        blt Dry Dzero @negY
        iconst sy 16
        dsub Db Done Db
        jmp @startRay
    negY:
        iconst sy -16
        dsub Ddy Dzero Ddy
    startRay:
        dmul Da Da Ddx
        dmul Db Db Ddy
    seek:
        blt Da Db @stepX
        add cell cell sy
        mov Ddist Db
        dadd Db Db Ddy
        iconst side 1
        jmp @sample
    stepX:
        add cell cell sx
        mov Ddist Da
        dadd Da Da Ddx
        iconst side 0
    sample:
        load8 tile cell 0
        beq tile zero @seek

        beq side zero @wallX
        dmul Da Drx Ddist
        dadd Da Da Dx
        jmp @wall
    wallX:
        dmul Da Dry Ddist
        dadd Da Da Dy
    wall:
        dmul Da Da Dtex
        dtoi u Da
        andi u u 63
        shli base tile 12
        add base base u
        ddiv Da Dlight Ddist
        dtoi shade Da
        addi shade shade 4
        blt shade maximum @wallLight
        mov shade maximum
    wallLight:
        muli t side 3
        sub shade shade t
        shli shade shade 8
        ddiv Da Dheight Ddist
        dtoi half Da
        sub row horizon half
        add stop horizon half
        iconst t 2097152
        div dv t half
        iconst v 0
        bge row zero @clampBottom
        mul v row dv
        sub v zero v
        iconst row 0
    clampBottom:
        blt stop height @drawColumn
        mov stop height
    drawColumn:
        muli at row 320
        add at at x
        muli stop stop 320
        add stop stop x
    wallPixel:
        shri t v 10
        andi t t 4032
        add t t base
        load8 texel t 0
        add texel texel shade
        load8 texel texel 24576
        store8 texel at 98304
        addi at at 320
        add v v dv
        blt at stop @wallPixel
        addi x x 1
        blt x width @column
        out phase
        addi phase phase 1
        andi phase phase 31
        jmp @frame
    ]],{"phase"})}
end
