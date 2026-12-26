# merOS Shield Android: Java katmani (tum yontemler native; mantik ui_android.cpp'de)
from dexgen import Cls, build, ACC_PUBLIC, ACC_PROTECTED

def classes():
    main = Cls("Lcom/meros/shield/Main;", "Landroid/app/Activity;")
    main.loadlib = "meros"
    main.ctor("()V")
    main.native("onCreate", "(Landroid/os/Bundle;)V", ACC_PROTECTED)
    main.native("onDestroy", "()V", ACC_PROTECTED)
    main.native("onPause", "()V", ACC_PROTECTED)
    main.native("onBackPressed", "()V")
    main.native("onNewIntent", "(Landroid/content/Intent;)V", ACC_PROTECTED)
    main.native("onConfigurationChanged", "(Landroid/content/res/Configuration;)V")

    view = Cls("Lcom/meros/shield/PageView;", "Landroid/view/View;")
    view.ctor("(Landroid/content/Context;)V")
    view.native("onDraw", "(Landroid/graphics/Canvas;)V", ACC_PROTECTED)
    view.native("onTouchEvent", "(Landroid/view/MotionEvent;)Z")
    view.native("onSizeChanged", "(IIII)V", ACC_PROTECTED)
    view.native("computeScroll", "()V")

    cb = Cls("Lcom/meros/shield/Cb;", "Ljava/lang/Object;",
             ["Ljava/lang/Runnable;", "Landroid/text/TextWatcher;", "Landroid/widget/TextView$OnEditorActionListener;",
              "Landroid/view/View$OnClickListener;", "Landroid/content/DialogInterface$OnClickListener;"])
    cb.field("id", "I")
    cb.ctor("()V")
    cb.native("run", "()V")
    cb.native("afterTextChanged", "(Landroid/text/Editable;)V")
    cb.native("beforeTextChanged", "(Ljava/lang/CharSequence;III)V")
    cb.native("onTextChanged", "(Ljava/lang/CharSequence;III)V")
    cb.native("onEditorAction", "(Landroid/widget/TextView;ILandroid/view/KeyEvent;)Z")
    cb.native("onClick", "(Landroid/view/View;)V")
    cb.native("onClick", "(Landroid/content/DialogInterface;I)V")
    return [main, view, cb]

if __name__ == "__main__":
    import sys
    open(sys.argv[1], "wb").write(build(classes()))
