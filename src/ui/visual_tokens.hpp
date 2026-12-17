#pragma once

#include<QColor>
#include<QFont>

namespace tide::ui::tokens{

    // 统一颜色和字体入口，组件不各自散落硬编码色值。
    inline const QColor paper="#F1EEE3";                 //测绘纸主背景
    inline const QColor ink="#243637";
    inline const QColor deep_water="#315954";            //棋盘底色
    inline const QColor empty_cell="#CAD9CC";             //空格底槽
    inline const QColor survey_blue="#165D73";
    inline const QColor muted_ink="#536A62";
    inline const QColor sand="#EBDDC7";
    inline const QColor terracotta="#B45E46";
    inline const QColor white="#FFFDF6";

    inline QColor tile_color(std::uint8_t exponent){
        // 指数越高颜色越深，超出调色阶后统一使用陶土色提醒高值块。
        switch(exponent){
        case 1:return QColor("#F5ECDD");
        case 2:return QColor("#EBDDC7");
        case 3:return QColor("#D0E0D6");
        case 4:return QColor("#AACABA");
        case 5:return QColor("#7CA398");
        case 6:return QColor("#619589");
        case 7:return QColor("#37645A");
        case 8:return QColor("#3E6F7D");
        case 9:return QColor("#364D6B");
        case 10:return QColor("#493F64");
        default:return terracotta;
        }
    }

    inline QColor tile_text_color(std::uint8_t exponent){
        return exponent>=7?white:ink;
    }

    inline QFont body_font(int point_size=11,QFont::Weight weight=QFont::Normal){
        QFont font("Segoe UI",point_size,weight);
        font.setStyleHint(QFont::SansSerif);
        return font;
    }

    inline QFont tile_font(int point_size=25,QFont::Weight weight=QFont::DemiBold){
        QFont font("Bahnschrift",point_size,weight);
        font.setStyleHint(QFont::SansSerif);
        return font;
    }

}
