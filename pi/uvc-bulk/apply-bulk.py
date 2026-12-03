#!/usr/bin/env python3
"""Adds a bulk mode to the Pi kernel's UVC gadget function (usb_f_uvc).

    python3 apply-bulk.py SOURCE_DIR

SOURCE_DIR holds the stock files from drivers/usb/gadget/function (Pi kernel
commit 0b41724521c9, 6.18.60+rpt). They are edited in place.

Why: the Clarion head unit's USB host (2.6.37, MUSB) corrupts the stock
isochronous camera stream, but shows a bulk camera cleanly (an MS2109 HDMI
grabber, and the Pi's GadgetFS prototype wrx-bulk-camera.py). The GadgetFS
prototype owns the whole USB controller, so it can't sit next to the WRX
stick and serial functions; this module can.

With the module parameter bulk=1:
  - the video endpoint is bulk (FS 64, HS 512, SS 1024 bytes) on streaming
    interface alternate setting 0; there is no alternate setting 1
  - streaming starts when the host commits the format (SET_CUR
    VS_COMMIT_CONTROL): the endpoint is enabled and a STREAMON event goes to
    userspace (GStreamer uvcsink). A commit while streaming restarts it.
  - SET_INTERFACE(streaming, 0) while streaming sends STREAMOFF (2.6.37's
    uvcvideo stops a bulk stream this way)
  - payloads are streaming_maxpacket bytes (configfs; e.g. 16384), one USB
    request per payload, as dwMaxPayloadTransferSize in the probe/commit
    data that userspace fills from the same configfs value
  - no zero-length packet after a full payload unless bulk_zlp=1 (the
    prototype sent none)
With bulk=0 (default) the module behaves exactly like the stock one.
"""
import pathlib
import sys

src = pathlib.Path(sys.argv[1])


def patch(name, edits):
    path = src / name
    text = path.read_text()
    for old, new in edits:
        if text.count(old) != 1:
            sys.exit(f"{name}: expected one match for:\n{old}")
        text = text.replace(old, new)
    path.write_text(text)
    print(f"patched {name}")


patch("uvc.h", [
    ("\t__u32 max_payload_size;",
     "\t__u32 max_payload_size;\n"
     "\tbool bulk_zlp;\t\t/* WRX bulk mode: ZLP after a full payload */\n"
     "\tbool bulk_min_header;\t/* WRX bulk mode: 2-byte payload headers */\n"
     "\tbool bulk_zero_fill;\t/* WRX bulk mode: empty packets between frames */"),
    ("\tunsigned int event_setup_out : 1;",
     "\tunsigned int event_setup_out : 1;\n"
     "\tunsigned int bulk_commit : 1;\t/* WRX bulk mode: commit data pending */"),
])

patch("uvc_video.c", [
    # Minimal 2-byte payload headers (no PTS/SCR) unless bulk_min_header=0,
    # like the GadgetFS prototype the Clarion showed at ~14 fps. The stock
    # code adds PTS and an SCR to every payload (12 bytes).
    ("\tif (video->queue.buf_used == 0 && ts.tv_sec) {",
     "\tif (video->bulk_min_header)\n"
     "\t\tgoto header_done;\n"
     "\n"
     "\tif (video->queue.buf_used == 0 && ts.tv_sec) {"),
    ("\tdata[0] = pos;\n",
     "header_done:\n"
     "\tdata[0] = pos;\n"),
    ("\treq->zero = video->payload_size == video->max_payload_size;",
     "\treq->zero = video->bulk_zlp &&\n"
     "\t\t    video->payload_size == video->max_payload_size;"),
    # The stock hw_submit loop keeps the endpoint fed with zero-length requests
    # when no video data is ready (made for isochronous). On a bulk endpoint
    # that is a busy loop: UVCG ran at ~97% of a core while the head unit was
    # in VIDEO (2026-12-02). Skipped unless bulk_zero_fill=1.
    ("\t\t\tif (list_empty(&video->req_free) ||\n"
     "\t\t\t    (atomic_read(&video->queued) > UVCG_REQ_MAX_ZERO_COUNT)) {",
     "\t\t\tif ((is_bulk && !video->bulk_zero_fill) ||\n"
     "\t\t\t    list_empty(&video->req_free) ||\n"
     "\t\t\t    (atomic_read(&video->queued) > UVCG_REQ_MAX_ZERO_COUNT)) {"),
])

# configfs accepts payload sizes up to 64 KiB (bulk); bind still clamps the
# isochronous case to 3072.
patch("uvc_configfs.c", [
    ("UVCG_OPTS_ATTR(streaming_maxpacket, streaming_maxpacket, 3072);",
     "UVCG_OPTS_ATTR(streaming_maxpacket, streaming_maxpacket, 65536);"),
])

patch("f_uvc.c", [
    # Parameters.
    ("static struct usb_interface_descriptor uvc_streaming_intf_alt0 = {",
     "/* WRX: bulk video endpoint, see apply-bulk.py */\n"
     "static bool bulk;\n"
     "module_param(bulk, bool, 0444);\n"
     "MODULE_PARM_DESC(bulk, \"Bulk video endpoint; streaming starts on commit (WRX)\");\n"
     "static bool bulk_zlp;\n"
     "module_param(bulk_zlp, bool, 0444);\n"
     "MODULE_PARM_DESC(bulk_zlp, \"Bulk mode: zero-length packet after a full payload\");\n"
     "static bool bulk_zero_fill;\n"
     "module_param(bulk_zero_fill, bool, 0444);\n"
     "MODULE_PARM_DESC(bulk_zero_fill, \"Bulk mode: empty packets between frames (stock behaviour; busy loop)\");\n"
     "static bool bulk_min_header = true;\n"
     "module_param(bulk_min_header, bool, 0444);\n"
     "MODULE_PARM_DESC(bulk_min_header, \"Bulk mode: 2-byte payload headers, no PTS/SCR\");\n"
     "\n"
     "static struct usb_interface_descriptor uvc_streaming_intf_alt0 = {"),
    # Bulk descriptor sets: endpoint only, attached to alternate setting 0.
    ("/* --------------------------------------------------------------------------\n"
     " * Control requests\n"
     " */",
     "static const struct usb_descriptor_header * const uvc_fs_streaming_bulk[] = {\n"
     "\t(struct usb_descriptor_header *) &uvc_fs_streaming_ep,\n"
     "\tNULL,\n"
     "};\n"
     "\n"
     "static const struct usb_descriptor_header * const uvc_hs_streaming_bulk[] = {\n"
     "\t(struct usb_descriptor_header *) &uvc_hs_streaming_ep,\n"
     "\tNULL,\n"
     "};\n"
     "\n"
     "static const struct usb_descriptor_header * const uvc_ss_streaming_bulk[] = {\n"
     "\t(struct usb_descriptor_header *) &uvc_ss_streaming_ep,\n"
     "\t(struct usb_descriptor_header *) &uvc_ss_streaming_comp,\n"
     "\tNULL,\n"
     "};\n"
     "\n"
     "/* --------------------------------------------------------------------------\n"
     " * Control requests\n"
     " */"),
    # Bulk start: on the commit data.
    ("static void\n"
     "uvc_function_ep0_complete(struct usb_ep *ep, struct usb_request *req)\n"
     "{",
     "/*\n"
     " * WRX bulk mode: the host has committed a format (UVC 1.0 bulk has no\n"
     " * alternate setting to select). Restart if already streaming, enable the\n"
     " * endpoint and ask userspace to start. Runs in the ep0 completion, like\n"
     " * set_alt runs in the setup handler.\n"
     " */\n"
     "static void uvc_bulk_start(struct uvc_device *uvc)\n"
     "{\n"
     "\tstruct usb_function *f = &uvc->func;\n"
     "\tstruct v4l2_event v4l2_event;\n"
     "\n"
     "\tif (uvc->state == UVC_STATE_DISCONNECTED || !uvc->video.ep)\n"
     "\t\treturn;\n"
     "\n"
     "\tif (uvc->state == UVC_STATE_STREAMING) {\n"
     "\t\tuvcg_info(f, \"bulk: commit while streaming, restarting\\n\");\n"
     "\t\tmemset(&v4l2_event, 0, sizeof(v4l2_event));\n"
     "\t\tv4l2_event.type = UVC_EVENT_STREAMOFF;\n"
     "\t\tv4l2_event_queue(&uvc->vdev, &v4l2_event);\n"
     "\t}\n"
     "\n"
     "\tif (!uvc->video.ep->enabled) {\n"
     "\t\tif (config_ep_by_speed(f->config->cdev->gadget, f,\n"
     "\t\t\t\t       uvc->video.ep) ||\n"
     "\t\t    usb_ep_enable(uvc->video.ep)) {\n"
     "\t\t\tuvcg_info(f, \"bulk: could not enable the video endpoint\\n\");\n"
     "\t\t\treturn;\n"
     "\t\t}\n"
     "\t}\n"
     "\tuvc->video.max_req_size = uvc->video.max_payload_size;\n"
     "\n"
     "\tuvcg_info(f, \"bulk: format committed, streaming on\\n\");\n"
     "\tmemset(&v4l2_event, 0, sizeof(v4l2_event));\n"
     "\tv4l2_event.type = UVC_EVENT_STREAMON;\n"
     "\tv4l2_event_queue(&uvc->vdev, &v4l2_event);\n"
     "}\n"
     "\n"
     "static void\n"
     "uvc_function_ep0_complete(struct usb_ep *ep, struct usb_request *req)\n"
     "{"),
    ("\t\tmemcpy(&uvc_event->data.data, req->buf, uvc_event->data.length);\n"
     "\t\tv4l2_event_queue(&uvc->vdev, &v4l2_event);\n"
     "\t}\n",
     "\t\tmemcpy(&uvc_event->data.data, req->buf, uvc_event->data.length);\n"
     "\t\tv4l2_event_queue(&uvc->vdev, &v4l2_event);\n"
     "\n"
     "\t\tif (uvc->bulk_commit) {\n"
     "\t\t\tuvc->bulk_commit = 0;\n"
     "\t\t\tif (req->status == 0)\n"
     "\t\t\t\tuvc_bulk_start(uvc);\n"
     "\t\t}\n"
     "\t}\n"),
    # Note a commit in the setup stage.
    ("\tuvc->event_setup_out = !(ctrl->bRequestType & USB_DIR_IN);\n"
     "\tuvc->event_length = le16_to_cpu(ctrl->wLength);\n",
     "\tuvc->event_setup_out = !(ctrl->bRequestType & USB_DIR_IN);\n"
     "\tuvc->event_length = le16_to_cpu(ctrl->wLength);\n"
     "\tuvc->bulk_commit = bulk && interface == uvc->streaming_intf &&\n"
     "\t\tctrl->bRequest == UVC_SET_CUR &&\n"
     "\t\t(le16_to_cpu(ctrl->wValue) >> 8) == UVC_VS_COMMIT_CONTROL;\n"),
    # No delayed status / endpoint juggling in bulk mode.
    ("\tstruct usb_composite_dev *cdev = uvc->func.config->cdev;\n"
     "\n"
     "\tif (disable_ep && uvc->video.ep)",
     "\tstruct usb_composite_dev *cdev = uvc->func.config->cdev;\n"
     "\n"
     "\t/*\n"
     "\t * Bulk mode never returns USB_GADGET_DELAYED_STATUS, and the endpoint\n"
     "\t * stays enabled between streams (it's enabled on commit).\n"
     "\t */\n"
     "\tif (bulk)\n"
     "\t\treturn;\n"
     "\n"
     "\tif (disable_ep && uvc->video.ep)"),
    ("\telse if (interface != uvc->streaming_intf)\n"
     "\t\treturn -EINVAL;\n"
     "\telse\n"
     "\t\treturn uvc->video.ep->enabled ? 1 : 0;",
     "\telse if (interface != uvc->streaming_intf)\n"
     "\t\treturn -EINVAL;\n"
     "\telse if (bulk)\n"
     "\t\treturn 0;\n"
     "\telse\n"
     "\t\treturn uvc->video.ep->enabled ? 1 : 0;"),
    ("\t/* TODO\n"
     "\tif (usb_endpoint_xfer_bulk(&uvc->desc.vs_ep))\n"
     "\t\treturn alt ? -EINVAL : 0;\n"
     "\t*/\n",
     "\tif (bulk) {\n"
     "\t\tif (alt)\n"
     "\t\t\treturn -EINVAL;\n"
     "\t\tif (uvc->state == UVC_STATE_STREAMING) {\n"
     "\t\t\tuvcg_info(f, \"bulk: alternate setting 0, streaming off\\n\");\n"
     "\t\t\tmemset(&v4l2_event, 0, sizeof(v4l2_event));\n"
     "\t\t\tv4l2_event.type = UVC_EVENT_STREAMOFF;\n"
     "\t\t\tv4l2_event_queue(&uvc->vdev, &v4l2_event);\n"
     "\t\t}\n"
     "\t\treturn 0;\n"
     "\t}\n"),
    # Descriptor set selection.
    ("\tif (!uvc_control_desc || !uvc_streaming_cls)\n"
     "\t\treturn ERR_PTR(-ENODEV);\n",
     "\tif (bulk) {\n"
     "\t\tif (speed >= USB_SPEED_SUPER)\n"
     "\t\t\tuvc_streaming_std = uvc_ss_streaming_bulk;\n"
     "\t\telse if (speed == USB_SPEED_HIGH)\n"
     "\t\t\tuvc_streaming_std = uvc_hs_streaming_bulk;\n"
     "\t\telse\n"
     "\t\t\tuvc_streaming_std = uvc_fs_streaming_bulk;\n"
     "\t}\n"
     "\n"
     "\tif (!uvc_control_desc || !uvc_streaming_cls)\n"
     "\t\treturn ERR_PTR(-ENODEV);\n"),
    # Endpoint sizing.
    ("\topts->streaming_interval = clamp(opts->streaming_interval, 1U, 16U);\n"
     "\topts->streaming_maxpacket = clamp(opts->streaming_maxpacket, 1U, 3072U);\n",
     "\topts->streaming_interval = clamp(opts->streaming_interval, 1U, 16U);\n"
     "\tif (bulk) {\n"
     "\t\t/*\n"
     "\t\t * streaming_maxpacket is the payload size here (it also becomes\n"
     "\t\t * dwMaxPayloadTransferSize); the packets are the bulk maximum.\n"
     "\t\t */\n"
     "\t\topts->streaming_maxpacket = clamp(opts->streaming_maxpacket,\n"
     "\t\t\t\t\t\t  512U, 65536U);\n"
     "\t\tuvc->video.max_payload_size = opts->streaming_maxpacket;\n"
     "\t\tuvc->video.bulk_zlp = bulk_zlp;\n"
     "\t\tuvc->video.bulk_min_header = bulk_min_header;\n"
     "\t\tuvc->video.bulk_zero_fill = bulk_zero_fill;\n"
     "\t\tuvc_streaming_intf_alt0.bNumEndpoints = 1;\n"
     "\t\tuvc_fs_streaming_ep.bmAttributes = USB_ENDPOINT_XFER_BULK;\n"
     "\t\tuvc_fs_streaming_ep.wMaxPacketSize = cpu_to_le16(64);\n"
     "\t\tuvc_fs_streaming_ep.bInterval = 0;\n"
     "\t\tuvc_hs_streaming_ep.bmAttributes = USB_ENDPOINT_XFER_BULK;\n"
     "\t\tuvc_hs_streaming_ep.wMaxPacketSize = cpu_to_le16(512);\n"
     "\t\tuvc_hs_streaming_ep.bInterval = 0;\n"
     "\t\tuvc_ss_streaming_ep.bmAttributes = USB_ENDPOINT_XFER_BULK;\n"
     "\t\tuvc_ss_streaming_ep.wMaxPacketSize = cpu_to_le16(1024);\n"
     "\t\tuvc_ss_streaming_ep.bInterval = 0;\n"
     "\t\tuvc_ss_streaming_comp.bmAttributes = 0;\n"
     "\t\tuvc_ss_streaming_comp.bMaxBurst = 0;\n"
     "\t\tuvc_ss_streaming_comp.wBytesPerInterval = 0;\n"
     "\t\tuvcg_info(f, \"bulk video endpoint, %u-byte payloads\\n\",\n"
     "\t\t\t  opts->streaming_maxpacket);\n"
     "\t\tgoto endpoints_sized;\n"
     "\t}\n"
     "\topts->streaming_maxpacket = clamp(opts->streaming_maxpacket, 1U, 3072U);\n"),
    ("\t/* Allocate endpoints. */\n"
     "\tif (opts->enable_interrupt_ep) {",
     "endpoints_sized:\n"
     "\t/* Allocate endpoints. */\n"
     "\tif (opts->enable_interrupt_ep) {"),
    # usb_ep_autoconfig() rewrites a bulk descriptor's wMaxPacketSize to the
    # full-speed 64 bytes. It is given the high-speed descriptor here, so put
    # 512 back, or the host moves the video in 64-byte packets (the Clarion
    # took ~64,000 DMA interrupts a second and managed 5 fps; 2026-11-26).
    ("	uvc->video.ep = ep;\n",
     "	uvc->video.ep = ep;\n"
     "	if (bulk) {\n"
     "		uvc_fs_streaming_ep.wMaxPacketSize = cpu_to_le16(64);\n"
     "		uvc_hs_streaming_ep.wMaxPacketSize = cpu_to_le16(512);\n"
     "		uvc_ss_streaming_ep.wMaxPacketSize = cpu_to_le16(1024);\n"
     "	}\n"),
])
print("bulk mode added")
